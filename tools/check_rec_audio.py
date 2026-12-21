# -*- coding: utf-8 -*-
"""R1234: `tools/check_rec_audio.py` —— 录屏音轨判据。

**四条"写错就静默坏掉"的约束**：
  ① 抽头 push/pull 必须**锁同一对象** —— 锁不同对象等于没锁，数据竞争只在压力下才发作；
     且 `push` 未录制时必须**零开销**返回（否则录不录都在复制音频）；
  ② `muxer.start()` **只允许一次**，且**两条轨格式都到齐**才允许 ——
     `MediaMuxer.start()` 二次调用或漏一条轨都抛异常；
  ③ 音频的喂/取必须和视频**在同一个循环** —— `MediaMuxer` 不是线程安全的；
  ④ 释放时**先关抽头**再停编码器，否则播放线程还在写已释放的缓冲。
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

    # ① 抽头
    push = _method_body(tv, "private void tapPush(short[] src, int pairs)")
    pull = _method_body(tv, "private int tapPull(short[] dst, int maxShorts)")
    for name, body in ((u"tapPush", push), (u"tapPull", pull)):
        if body is None:
            problems.append(u"找不到 %s" % name)
        elif "synchronized (tapBuf)" not in body:
            problems.append(u"%s 没有锁 tapBuf" % name)
    if push is not None and "if (!mp4AudioOn) return;" not in push:
        problems.append(u"tapPush 未在未录制时提前返回（白白复制音频）")

    # 播放线程必须调用 push
    if "tapPush(buf, got)" not in tv:
        problems.append(u"播放线程没有调用 tapPush（音轨会是静音）")

    # ② muxer 只启动一次 + 两条轨齐
    body = _method_body(tv, "private void maybeStartMuxer()")
    if body is None:
        problems.append(u"找不到 maybeStartMuxer")
    else:
        if "if (mp4MuxerStarted) return;" not in body:
            problems.append(u"maybeStartMuxer 缺少只启动一次的保护")
        if "mp4VideoFmt" not in body:
            problems.append(u"没有检查视频格式就绪")
        if "mp4AudioFmt" not in body:
            problems.append(u"没有检查音频格式就绪（单轨就启动会抛异常）")
    total_starts = len(re.findall(r"mp4Muxer\.start\(\)", tv))
    if total_starts != 1:
        problems.append(u"mp4Muxer.start() 出现 %d 次（只允许 1 次，在 maybeStartMuxer 内）" % total_starts)

    # ③ 同一循环
    loop = _method_body(tv, "private void mp4Loop()")
    if loop is None:
        problems.append(u"找不到 mp4Loop")
    else:
        if loop.count("dequeueOutputBuffer") < 2:
            problems.append(u"mp4Loop 里只取了一路输出（音频应同循环）")
        if "tapPull(" not in loop:
            problems.append(u"mp4Loop 没有从抽头取音频")
        if "aEos" not in loop:
            problems.append(u"mp4Loop 没有音频 EOS（尾音会丢）")
        if "while (true)" not in loop:
            problems.append(u"mp4Loop 不是单循环结构")

    # ④ 释放顺序
    rel = _method_body(tv, "private void releaseMp4()")
    if rel is None:
        problems.append(u"找不到 releaseMp4")
    else:
        i_off = rel.find("mp4AudioOn = false")
        i_aac = rel.find("aacCodec")
        if i_off < 0:
            problems.append(u"releaseMp4 没有先关抽头")
        elif i_aac >= 0 and i_off > i_aac:
            problems.append(u"releaseMp4 先动编码器后关抽头（播放线程仍在写）")

    # AAC 参数
    if "AACObjectLC" not in tv:
        problems.append(u"AAC 没有指定 AAC-LC")
    if "KEY_BIT_RATE, 128000" not in tv:
        problems.append(u"AAC 没有设码率")
    return problems


def selftest():
    tv = _read_java_bundle(JAVA, REPO)
    import tempfile
    body = _method_body(tv, "private void maybeStartMuxer()")
    if body is None or "mp4AudioFmt" not in body:
        print(u"FAIL: 构造不出反向样本")
        return 1
    bad_body = body.replace("if (aacCodec != null && !mp4AudioFmt) return;",
                            "if (false) return;", 1)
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
        ok = any(u"单轨就启动" in p or u"没有检查音频格式" in p for p in scan())
    finally:
        globals()["JAVA"] = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 单轨就启动能被检出")
        return 0
    print(u"FAIL: 单轨启动没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    print(u"录屏音轨检查：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 抽头同锁且可零开销、muxer 单次启动且双轨齐、音频同循环、释放先关抽头")
    return 0


if __name__ == "__main__":
    sys.exit(main())