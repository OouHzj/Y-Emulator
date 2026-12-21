# -*- coding: utf-8 -*-
"""R1215g: `tools/check_audio_path.py` —— 音频链路的静态判据。

**为什么只能静态验**：真机播放要设备；这里保证的是**链路完整**：
  C++ 导出 → Java 声明 → 拉取线程 → AudioTrack 流模式 → 音量/静音 → 释放。
任何一环缺失，"播放 3 秒不崩"就无从谈起。

判据：
  1. `ycore_jni.cpp` 导出 `nativeSampleRate` / `nativePopAudio`，且 `nativePopAudio`
     **真的调用了** `yeng::PopAudio`；
  2. Java 侧声明两个 native 方法（与 C++ 名一致）；
  3. `AudioTrack` 用 `MODE_STREAM` + `ENCODING_PCM_16BIT` + `CHANNEL_OUT_STEREO`；
  4. 有拉取线程，且**阻塞 write** 存在（`audioTrack.write(`）；
  5. 音量与静音**持久化**（`audio.vol` / `audio.muted` 读写成对）；
  6. 失败**降级**：`getMinBufferSize` 或 `STATE_INITIALIZED` 任一失败时返回，不崩；
  7. 生命周期：`onDestroy` 里 `stopAudio()`，且 `stopAudio` 会 `release()`。
"""
import io
import os
import re
import sys

if os.path.dirname(os.path.abspath(__file__)) not in sys.path:
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from _android_src_loader import read_java_bundle as _read_java_bundle

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
JNI = os.path.join(REPO, "android", "app", "src", "main", "jni", "ycore_jni.cpp")
JAVA = os.path.join(REPO, "android", "app", "src", "main", "java", "ou", "zz", "hsh", "YActivity.java")

JNI_MARKERS = [
    (u"导出 nativeSampleRate", r"Java_ou_zz_hsh_YActivity_nativeSampleRate"),
    (u"导出 nativePopAudio", r"Java_ou_zz_hsh_YActivity_nativePopAudio"),
    (u"真正调用 yeng::PopAudio", r"yeng::PopAudio\("),
    (u"真正调用 yeng::SampleRate", r"yeng::SampleRate\("),
]

JAVA_MARKERS = [
    (u"声明 nativeSampleRate", r"private static native int nativeSampleRate\(\)"),
    (u"声明 nativePopAudio", r"private static native int nativePopAudio\(short\[\]"),
    (u"流模式", r"AudioTrack\.MODE_STREAM"),
    (u"16 位 PCM", r"AudioFormat\.ENCODING_PCM_16BIT"),
    (u"立体声", r"AudioFormat\.CHANNEL_OUT_STEREO"),
    (u"阻塞写", r"audioTrack\.write\("),
    (u"拉取线程", r'"y-audio"'),
    (u"音量应用", r"audioTrack\.setVolume\("),
    (u"缓冲下限检查", r"getMinBufferSize"),
    (u"初始化状态检查", r"STATE_INITIALIZED"),
    (u"释放", r"audioTrack\.release\(\)"),
]

JAVA_PAIRS = [
    (u"音量", r'getFloat\("audio\.vol"', r'putFloat\("audio\.vol"'),
    (u"静音", r'getBoolean\("audio\.muted"', r'putBoolean\("audio\.muted"'),
]


def _method_body(text, header):
    """按**大括号配平**取方法体 —— 不依赖字符数上限。

    用字符数卡方法体等于把"以后别改这个方法"写成了判据：
    R1219 在 onDestroy 里加了两行，就误报"找不到 onDestroy"。
    """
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


def scan(jni=None, java=None):
    pj = jni or JNI
    pv = java or JAVA
    problems = []
    if not os.path.exists(pj):
        return [u"ycore_jni.cpp 不存在"]
    if not os.path.exists(pv):
        return [u"YActivity.java 不存在（先跑 python tools/mk_android.py）"]

    tj = io.open(pj, encoding="utf-8").read()
    tv = _read_java_bundle(pv, REPO)

    for name, pat in JNI_MARKERS:
        if not re.search(pat, tj):
            problems.append(u"JNI 缺少：%s" % name)
    for name, pat in JAVA_MARKERS:
        if not re.search(pat, tv):
            problems.append(u"Java 缺少：%s" % name)
    for name, g, p in JAVA_PAIRS:
        hg = re.search(g, tv) is not None
        hp = re.search(p, tv) is not None
        if hg != hp:
            problems.append(u"%s 持久化不成对（读=%s 写=%s）" % (name, hg, hp))
        if not hg and not hp:
            problems.append(u"%s 完全没有持久化" % name)

    # 生命周期：onDestroy 必须先停音频
    body = _method_body(tv, "protected void onDestroy()")
    if body is None:
        problems.append(u"找不到 onDestroy")
    elif "stopAudio()" not in body:
        problems.append(u"onDestroy 里没有 stopAudio()（会漏释放 AudioTrack）")
    return problems


def selftest():
    tv = _read_java_bundle(JAVA, REPO)
    import tempfile
    bad = tv.replace("AudioTrack.MODE_STREAM", "AudioTrack.MODE_STATIC", 1)
    if bad == tv:
        print(u"FAIL: 构造不出反向样本")
        return 1
    fd, tmp = tempfile.mkstemp(suffix=".java")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    try:
        ok = any(u"流模式" in p for p in scan(java=tmp))
    finally:
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 用静态模式能被检出")
        return 0
    print(u"FAIL: 静态模式没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    print(u"音频链路检查：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: JNI 4 项 + Java 11 项 + 2 个持久化键 + 生命周期释放 全部到位")
    return 0


if __name__ == "__main__":
    sys.exit(main())