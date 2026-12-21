# -*- coding: utf-8 -*-
"""R1233: `tools/check_mp4_path.py` —— mp4 录屏链路判据。

**三件"写错就静默坏掉"的事，逐条断言**：
  ① **输入与输出必须同一个循环** —— 只喂不取，编码器缓冲满后**永久阻塞**；
  ② **`muxer.start()` 必须在 `INFO_OUTPUT_FORMAT_CHANGED` 之后** ——
     提前 start，`writeSampleData` 直接抛 `IllegalStateException`；
  ③ **结束要送 EOS 并 drain 到 EOS 标志** —— 直接 stop 会丢掉尾帧、时长偏短。

另外：
  4. 必须用 `nativeGrabNv12`（R1232 考卷验证过的转换），**不许在 Java 里重写一遍**；
  5. 不支持时**回退 ZIP** 并告知（不出现"看着录上了其实是空文件"）；
  6. `onDestroy` 必须收尾 mp4。
"""
import io
import os
import re
import sys

if os.path.dirname(os.path.abspath(__file__)) not in sys.path:
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from _android_src_loader import read_java_bundle as _read_java_bundle

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
JAVA = os.path.join(REPO, "android", "app", "src", "main", "java", "ou", "zz", "hsh", "YActivity.java")


def _method_body(text, header):
    i = text.find(header)
    if i < 0:
        return None
    j = text.find("{", i)
    if j < 0:
        return None
    depth = 0
    for k in range(j, len(text)):
        c = text[k]
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return text[j + 1:k]
    return None


def scan():
    if not os.path.exists(JAVA):
        return [u"YActivity.java 不存在（先跑 python tools/mk_android.py）"]
    tv = _read_java_bundle(JAVA, REPO)
    problems = []

    body = _method_body(tv, "private void mp4Loop()")
    if body is None:
        problems.append(u"找不到 mp4Loop")
    else:
        has_in = "dequeueInputBuffer" in body
        has_out = "dequeueOutputBuffer" in body
        if not has_in:
            problems.append(u"mp4Loop 里没有喂输入")
        if not has_out:
            problems.append(u"mp4Loop 里没有取输出（会永久阻塞）")
        if has_in and has_out:
            i_in = body.find("dequeueInputBuffer")
            i_out = body.find("dequeueOutputBuffer")
            # 两者必须在同一个 while 内：粗略判据是都在 body 中且 while 只出现一次
            if body.count("while (") != 1:
                problems.append(u"mp4Loop 里 while 不止一个（输入/输出可能被拆到不同循环）")

    # muxer.start() 必须在 FORMAT_CHANGED 分支内
    if "INFO_OUTPUT_FORMAT_CHANGED" not in tv:
        problems.append(u"没有处理 INFO_OUTPUT_FORMAT_CHANGED")
    else:
        # R1234: start 已收进 maybeStartMuxer，判据改为"必须由格式标志把关"
        _mb = _method_body(tv, "private void maybeStartMuxer()")
        if "mp4Muxer.start()" not in tv:
            problems.append(u"没有 mp4Muxer.start()")
        elif _mb is None:
            problems.append(u"muxer.start() 不在 maybeStartMuxer 内（应在受控入口）")
        elif "if (!mp4VideoFmt) return;" not in _mb:
            problems.append(u"缺少视频格式校验（格式未就绪就启动会抛异常）")

    if "BUFFER_FLAG_END_OF_STREAM" not in tv:
        problems.append(u"没有送 EOS（尾帧会丢、时长偏短）")

    if "nativeGrabNv12(" not in tv:
        problems.append(u"没有用 nativeGrabNv12（转换必须走 R1232 考过的实现）")
    # 不许在 Java 里重写转换
    if re.search(r"0x1F\b.*>>\s*11", tv) and "nativeGrabNv12" in tv:
        problems.append(u"Java 里又写了一遍 RGB565 展开（与考卷版本重复）")

    # 回退
    if "startMp4Recorder()" not in tv:
        problems.append(u"没有 startMp4Recorder")
    if "packRecording()" not in tv:
        problems.append(u"没有 ZIP 回退路径")

    d = _method_body(tv, "protected void onDestroy()")
    if d is None:
        problems.append(u"找不到 onDestroy")
    elif "stopMp4Recorder()" not in d:
        problems.append(u"onDestroy 没有停 mp4（会漏 muxer）")
    return problems


def selftest():
    tv = _read_java_bundle(JAVA, REPO)
    import tempfile
    body = _method_body(tv, "private void maybeStartMuxer()")
    if body is None or "mp4VideoFmt" not in body:
        print(u"FAIL: 构造不出反向样本")
        return 1
    bad_body = body.replace("if (!mp4VideoFmt) return;", "if (false) return;", 1)
    if bad_body == body:
        print(u"FAIL: 样本构造失败")
        return 1
    bad = tv.replace(body, bad_body, 1)
    fd, tmp = tempfile.mkstemp(suffix=".java")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    orig = JAVA
    try:
        globals()["JAVA"] = tmp
        ok = any(u"缺少视频格式校验" in p for p in scan())
    finally:
        globals()["JAVA"] = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 格式未齐就启动 muxer 能被检出")
        return 0
    print(u"FAIL: 格式未齐就启动没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    print(u"mp4 录屏检查：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 输入输出同循环、muxer 在格式就绪后启动、EOS 收尾、走考过的转换、有 ZIP 回退")
    return 0


if __name__ == "__main__":
    sys.exit(main())