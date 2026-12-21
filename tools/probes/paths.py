# -*- coding: utf-8 -*-
"""探针工具的唯一路径事实（R1461）。

R1460 搜局合并时，12 个探针各自算 `REPO = dirname(dirname(__file__))`，
多一层目录就全部指错，12 道闸门同时红。
现在只有这一处定义：以后再搬家，只改这一行。
"""
import os

TOOLS = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))   # .../tools
REPO = os.path.dirname(TOOLS)                                         # .../<repo>
PROBES = os.path.join(TOOLS, "probes")
DOCS = os.path.join(REPO, "docs")
CORE = os.path.join(REPO, "src", "core")
BUILD = os.path.join(REPO, "build")
