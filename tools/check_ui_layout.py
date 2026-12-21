# -*- coding: utf-8 -*-
"""R1228: `tools/check_ui_layout.py` —— 界面布局判据（整合后不许回退）。

**为什么要闸门**：按钮是"一次加一个"堆上去的，从来没人管总量。
等发现挡住画面时已经有 10 个。判据把**数量**与**去向**都写死：

  1. 主界面（`root.addView`）上的**按钮**不超过 **3 个**（☰ / 换游戏 / 存档）；
  2. 那 10 个设置类按钮必须出现在 `drawer.addView(...)` 里；
  3. 抽屉必须套 `ScrollView` 且高度有上限（17 行在横屏会溢出）；
  4. `toggleDrawer` 必须操作 `drawerScroll`（操作 `drawer` 会让滚动容器不显示）。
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

MAIN_BUTTONS = ["menuBtn", "changeBtn", "saveBtn"]
# R1332d: 按**功能**检查，不按按钮变量名。
#   原因：快捷条那批按钮（shotBtn 等）在快捷条收起时被设 GONE，
#   抽屉里必须另建独立按钮，于是变量名对不上了 —— 但用户要的是"功能能用到"。
DRAWER_FEATURES = {
    u"截图":     u"takeShot(",
    u"存档槽":   u"showSlots(",
    u"金手指":   u"showCheats(",
    u"倍速":     u"host.showSpeedPicker(",
    u"横竖屏":   u"applyOrientation(",
}
# 这些按钮只存在于抽屉（不复用快捷条），仍按变量名查
DRAWER_BUTTONS = ["padBtn", "screenBtn", "libBtn", "calBtn", "themeBtn", "langBtn"]
MAX_MAIN_BUTTONS = 3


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

    # 主界面上的按钮数量
    main = re.findall(r"root\.addView\((menuBtn|changeBtn|saveBtn|padBtn|screenBtn|cheatBtn|"
                      r"speedBtn|shotBtn|rotateBtn|libBtn|calBtn|themeBtn|langBtn)\b", tv)
    if len(main) > MAX_MAIN_BUTTONS:
        problems.append(u"主界面按钮 %d 个，超过上限 %d（%s）"
                        % (len(main), MAX_MAIN_BUTTONS, u",".join(main)))
    for b in MAIN_BUTTONS:
        if b not in main:
            problems.append(u"主界面缺少必需按钮 %s" % b)

    # R1229: 设置类按钮必须在 fillDrawer 内排布（从 drawer.addView 改为 box.addView）
    fill_body = _method_body(tv, "private void fillDrawer(android.widget.LinearLayout box)")
    if fill_body is None:
        problems.append(u"找不到 fillDrawer")
        fill_body = u""
    for b in DRAWER_BUTTONS:
        # R1318o: 接受 box.addView(X) 与 addToBox(box, X) 两种写法
        _pat = r"(?:box\.addView\(%s\)|addToBox\(box,\s*%s\))" % (b, b)
        if not re.search(_pat, fill_body):
            problems.append(u"%s 没有挂在抽屉里" % b)
        if re.search(r"root\.addView\(%s\b" % b, tv):
            problems.append(u"%s 仍在主界面上" % b)

    # R1332d: 功能入口检查 —— 抽屉里必须有调用该功能的按钮
    for feat, call in DRAWER_FEATURES.items():
        if call not in fill_body:
            problems.append(u"抽屉里没有「%s」入口（缺 %s 调用）" % (feat, call))

    # R1229: 分组标题必须齐全，且 fillDrawer 要能重建
    for g in (u"画面与输入", u"存档与库", u"工具", u"触摸校准"):
        if not re.search(r'drawerHeader\(box, "%s"\)' % g, tv):
            problems.append(u"缺少分组标题：%s" % g)
    if fill_body and "removeAllViews()" not in fill_body:
        problems.append(u"fillDrawer 没有 removeAllViews()（refill 会重复叠加）")

    on_create = _method_body(tv, "protected void onCreate(Bundle b)")
    if on_create and "refillDrawer()" not in on_create:
        problems.append(u"onCreate 里没有 refillDrawer()（抽屉只剩标题）")

    # 不许有重复项：抽屉里不得再出现独立的「截图」「换游戏」行
    for dup in (u'box.addView(drawerBtn(t("截图（存到 图片/Y/）")',
                u'box.addView(drawerBtn(t("换游戏")'):
        if dup in tv:
            problems.append(u"抽屉里还有重复项（与主界面同一动作）")

    # 抽屉要能滚
    if not re.search(r"drawerScroll = new android\.widget\.ScrollView", tv):
        problems.append(u"抽屉没有套 ScrollView（17 行会溢出横屏）")
    if not re.search(r"heightPixels \* 0\.72f", tv):
        problems.append(u"抽屉高度没有上限（会铺出屏幕外）")

    body = _method_body(tv, "private void toggleDrawer()")
    if body is None:
        problems.append(u"找不到 toggleDrawer")
    elif "drawerScroll.setVisibility" not in body:
        problems.append(u"toggleDrawer 操作的不是 drawerScroll（滚动容器不会显示）")
    return problems


def selftest():
    tv = _read_java_bundle(JAVA, REPO)
    # R1332f: 必须删**抽屉里**那一处 —— showCheats() 在快捷条也有一处，
    #   只删第一处的话抽屉入口还在，闸门报 0 是正确的（不是闸门错）。
    bad = tv
    fb = _method_body(tv, "private void fillDrawer(android.widget.LinearLayout box)")
    if fb and u"showCheats()" in fb:
        bad = tv.replace(fb, fb.replace(u"showCheats()", u"/*removed*/", 1), 1)
    if bad == tv:
        # 退回变量名写法（兼容旧源码）
        bad = tv.replace("addToBox(box, cheatBtn);", "root.addView(cheatBtn, cheatLp);", 1)
    if bad == tv:
        print(u"FAIL: 构造不出反向样本")
        return 1
    orig_loader = globals()["_read_java_bundle"]
    try:
        globals()["_read_java_bundle"] = lambda p, r=None: bad
        ok = any(u"仍在主界面上" in p or u"超过上限" in p
                 or u"没有「" in p or u"入口" in p for p in scan())
    finally:
        globals()["_read_java_bundle"] = orig_loader
    if ok:
        print(u"OK: 反向验证通过 —— 按钮搬回主界面能被检出")
        return 0
    print(u"FAIL: 按钮搬回主界面没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    print(u"界面布局检查：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 主界面 3 个按钮、4 组抽屉（画面/存档/工具/校准）、可滚封顶、无重复项")
    return 0


if __name__ == "__main__":
    sys.exit(main())