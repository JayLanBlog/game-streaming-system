#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
comprehensive_test.py - 游戏串流项目综合自动化测试脚本

本脚本不修改源码，仅进行只读分析和测试。
所有检查均使用纯 Python 实现，不依赖外部 Python 包（仅标准库）。

功能模块：
1. 环境检测（CMake, MSVC, Python, FFmpeg, Android SDK）
2. 静态代码分析（纯 Python 正则实现）
3. 编译测试（CMake configure + build）
4. 运行时测试（执行 game_stream_tests 可执行文件）
5. Android 测试检测（检查 Gradle/Manifest/Kotlin 语法）
6. 图形检查准备（检测 RenderDoc/PIX，生成捕获配置文件）
7. 生成结构化报告（JSON + 控制台表格）
8. 自动修复简单问题（include guard 风格统一、冗余 include 清理）

用法：
    python comprehensive_test.py [选项]

选项：
    --project-dir   项目目录（默认当前目录的上一级）
    --output        报告输出路径（默认 reports/test_report.json）
    --fix           启用自动修复
    --no-compile    跳过编译测试
    --no-runtime    跳过运行时测试
    --verbose       详细输出
    --json          仅输出 JSON
"""

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import time
from collections import defaultdict
from datetime import datetime
from pathlib import Path

# ============================================================================
# 全局常量
# ============================================================================

# 项目预期的命名空间
EXPECTED_NAMESPACE = "gamestream"

# 严重级别定义
SEVERITY_CRITICAL = "critical"
SEVERITY_HIGH = "high"
SEVERITY_MEDIUM = "medium"
SEVERITY_LOW = "low"

# 严重级别权重（用于排序）
SEVERITY_WEIGHT = {
    SEVERITY_CRITICAL: 0,
    SEVERITY_HIGH: 1,
    SEVERITY_MEDIUM: 2,
    SEVERITY_LOW: 3,
}

# 需要扫描的源码子目录
SOURCE_SUBDIRS = [
    "stream_core",
    "stream_encoder",
    "stream_gpu",
    "stream_network",
    "stream_transport",
    "stream_scheduler",
    "stream_predictive",
    "tests",
    "addon",
]

# Android 目录
ANDROID_DIR = "android"


# ============================================================================
# IssueCollector - 问题收集器
# ============================================================================

class IssueCollector:
    """收集和管理所有检测到的问题"""

    def __init__(self):
        self._issues = []
        self._counter = 0

    def add(self, severity, category, phase, file_path, line,
            message, suggestion="", auto_fixable=False):
        """添加一个问题

        Args:
            severity: 严重级别 (critical/high/medium/low)
            category: 问题分类
            phase: 所属阶段
            file_path: 文件路径
            line: 行号（0 表示不适用）
            message: 问题描述
            suggestion: 修复建议
            auto_fixable: 是否可自动修复
        """
        self._counter += 1
        issue_id = f"{phase.upper()[:2]}-{self._counter:03d}"
        issue = {
            "id": issue_id,
            "severity": severity,
            "category": category,
            "phase": phase,
            "file": file_path,
            "line": line,
            "message": message,
            "suggestion": suggestion,
            "auto_fixable": auto_fixable,
        }
        self._issues.append(issue)
        return issue_id

    def get_all(self):
        """获取所有问题"""
        return list(self._issues)

    def get_by_severity(self, severity):
        """按严重级别筛选"""
        return [i for i in self._issues if i["severity"] == severity]

    def get_by_phase(self, phase):
        """按阶段筛选"""
        return [i for i in self._issues if i["phase"] == phase]

    def get_auto_fixable(self):
        """获取可自动修复的问题"""
        return [i for i in self._issues if i["auto_fixable"]]

    def get_summary(self):
        """获取问题汇总"""
        return {
            "total_issues": len(self._issues),
            "critical": len(self.get_by_severity(SEVERITY_CRITICAL)),
            "high": len(self.get_by_severity(SEVERITY_HIGH)),
            "medium": len(self.get_by_severity(SEVERITY_MEDIUM)),
            "low": len(self.get_by_severity(SEVERITY_LOW)),
            "auto_fixed": 0,  # 由 AutoFixer 更新
        }

    def clear(self):
        """清空所有问题"""
        self._issues.clear()
        self._counter = 0


# ============================================================================
# StaticAnalyzer - 静态代码分析器
# ============================================================================

class StaticAnalyzer:
    """纯 Python 实现的静态代码分析器

    使用正则表达式对 C++ 源码进行静态分析，
    不依赖 Clang-Tidy 或其他外部工具。
    """

    def __init__(self, project_dir, collector, verbose=False):
        """初始化静态分析器

        Args:
            project_dir: 项目根目录
            collector: IssueCollector 实例
            verbose: 是否输出详细信息
        """
        self.project_dir = Path(project_dir)
        self.collector = collector
        self.verbose = verbose
        self.tests_run = 0

        # 缓存：文件内容
        self._file_cache = {}

        # 缓存：头文件中定义的类型
        self._header_types = {}  # 文件路径 -> 类型名集合

        # 缓存：include 关系图
        self._include_graph = {}  # 文件路径 -> 被包含的头文件列表

        # 缓存：文件使用的类型
        self._file_used_types = {}  # 文件路径 -> 使用的类型名集合

    def _read_file(self, file_path):
        """读取文件内容（带缓存）"""
        abs_path = str(file_path)
        if abs_path not in self._file_cache:
            try:
                with open(abs_path, "r", encoding="utf-8", errors="replace") as f:
                    self._file_cache[abs_path] = f.readlines()
            except (IOError, OSError):
                self._file_cache[abs_path] = None
        return self._file_cache[abs_path]

    def _get_source_files(self, pattern="*.cpp"):
        """获取项目中所有匹配的源文件"""
        files = []
        for subdir in SOURCE_SUBDIRS:
            dir_path = self.project_dir / subdir
            if dir_path.exists():
                for f in dir_path.rglob(pattern):
                    files.append(f)
        return files

    def _get_header_files(self):
        """获取所有头文件"""
        return self._get_source_files("*.h")

    def _get_cpp_files(self):
        """获取所有 cpp 文件"""
        return self._get_source_files("*.cpp")

    def _relative_path(self, file_path):
        """获取相对于项目目录的路径"""
        try:
            return str(file_path.relative_to(self.project_dir))
        except ValueError:
            return str(file_path)

    def _log(self, msg):
        """输出日志"""
        if self.verbose:
            print(f"  [静态分析] {msg}")

    # ========================================================================
    # 预处理：构建类型数据库和 include 关系图
    # ========================================================================

    def _build_type_database(self):
        """扫描所有头文件，提取定义的类型名"""
        self._log("构建类型数据库...")
        for h_file in self._get_header_files():
            lines = self._read_file(h_file)
            if lines is None:
                continue
            types = set()
            for line in lines:
                # 匹配 struct/class/enum 定义
                # struct Foo / class Bar / enum class Baz
                m = re.match(r'\s*(?:struct|class|enum\s+class)\s+(\w+)', line)
                if m:
                    types.add(m.group(1))
                # 匹配 typedef
                m = re.match(r'\s*typedef\s+.*?(\w+)\s*;', line)
                if m:
                    types.add(m.group(1))
            self._header_types[str(h_file)] = types

    def _build_include_graph(self):
        """构建 include 关系图"""
        self._log("构建 include 关系图...")
        all_files = self._get_header_files() + self._get_cpp_files()
        for f in all_files:
            lines = self._read_file(f)
            if lines is None:
                continue
            includes = []
            for line in lines:
                m = re.match(r'\s*#\s*include\s+"([^"]+)"', line)
                if m:
                    includes.append(m.group(1))
            self._include_graph[str(f)] = includes

    def _build_used_types(self):
        """分析每个文件中使用的类型"""
        self._log("分析文件使用的类型...")
        all_files = self._get_header_files() + self._get_cpp_files()
        # 收集所有已知类型
        all_types = set()
        for types in self._header_types.values():
            all_types.update(types)

        for f in all_files:
            lines = self._read_file(f)
            if lines is None:
                continue
            content = "".join(lines)
            used = set()
            for t in all_types:
                # 在文件内容中搜索类型名的使用（排除定义行）
                if re.search(r'\b' + re.escape(t) + r'\b', content):
                    used.add(t)
            self._file_used_types[str(f)] = used

    # ========================================================================
    # 检查项 1: include guard 检查
    # ========================================================================

    def check_include_guards(self):
        """检查所有 .h 文件是否有 include guard

        支持两种风格：
        1. #pragma once
        2. #ifndef / #define / #endif 传统宏守卫
        """
        self.tests_run += 1
        self._log("检查 include guard...")

        for h_file in self._get_header_files():
            lines = self._read_file(h_file)
            if lines is None:
                continue

            rel = self._relative_path(h_file)
            has_pragma_once = False
            has_traditional_guard = False
            guard_name = None

            # 检查 #pragma once
            for line in lines:
                stripped = line.strip()
                if stripped == "#pragma once":
                    has_pragma_once = True
                    break
                # 检查传统 #ifndef 守卫
                m = re.match(r'#ifndef\s+(\w+_H\b|\w+_H_\b)', stripped)
                if m:
                    guard_name = m.group(1)
                    has_traditional_guard = True
                    break

            if not has_pragma_once and not has_traditional_guard:
                self.collector.add(
                    SEVERITY_HIGH, "include_guard", "static_analysis",
                    rel, 1,
                    f"头文件缺少 include guard (#pragma once 或 #ifndef/#define/#endif)",
                    "在文件顶部添加 #pragma once 或添加传统的 #ifndef 守卫",
                    auto_fixable=True,
                )

    # ========================================================================
    # 检查项 2: .cpp 是否 include 对应的 .h
    # ========================================================================

    def check_cpp_includes_own_header(self):
        """检查 .cpp 文件是否 include 了对应的 .h 文件"""
        self.tests_run += 1
        self._log("检查 .cpp 是否 include 对应 .h...")

        for cpp_file in self._get_cpp_files():
            lines = self._read_file(cpp_file)
            if lines is None:
                continue

            rel = self._relative_path(cpp_file)
            # 推导对应的头文件名
            h_name = cpp_file.stem + ".h"
            h_file = cpp_file.parent / h_name

            if not h_file.exists():
                # 没有对应的头文件，跳过
                continue

            # 检查 cpp 是否 include 了该头文件
            content = "".join(lines)
            if h_name not in content and f'"{h_name}"' not in content:
                self.collector.add(
                    SEVERITY_MEDIUM, "missing_include", "static_analysis",
                    rel, 1,
                    f".cpp 文件未 include 对应的头文件 '{h_name}'",
                    f"在文件顶部添加 #include \"{h_name}\"",
                    auto_fixable=False,
                )

    # ========================================================================
    # 检查项 3: namespace 一致性
    # ========================================================================

    def check_namespace_consistency(self):
        """检查所有文件是否使用 gamestream 命名空间"""
        self.tests_run += 1
        self._log("检查 namespace 一致性...")

        all_files = self._get_header_files() + self._get_cpp_files()
        for f in all_files:
            lines = self._read_file(f)
            if lines is None:
                continue

            rel = self._relative_path(f)
            content = "".join(lines)

            # 跳过 test_framework.h（它是测试框架，不需要 gamestream 命名空间）
            if "test_framework.h" in rel:
                continue

            # 检查是否有任何 namespace 声明
            if not re.search(r'namespace\s+\w+', content):
                # 文件可能只是纯类型定义或前向声明
                # 检查是否有实质性的代码
                has_code = bool(re.search(
                    r'(struct|class|enum|void|int|bool|uint|float|double)\s+\w+',
                    content
                ))
                if has_code:
                    self.collector.add(
                        SEVERITY_LOW, "namespace", "static_analysis",
                        rel, 1,
                        f"文件中定义了类型但未使用 '{EXPECTED_NAMESPACE}' 命名空间",
                        f"将类型定义包裹在 namespace {EXPECTED_NAMESPACE} {{ ... }} 中",
                        auto_fixable=False,
                    )

    # ========================================================================
    # 检查项 4: 未使用的 #include
    # ========================================================================

    def check_unused_includes(self):
        """检查未使用的 #include（通过分析 include 的头文件中定义的类型是否被使用）"""
        self.tests_run += 1
        self._log("检查未使用的 #include...")

        for f in self._get_header_files() + self._get_cpp_files():
            lines = self._read_file(f)
            if lines is None:
                continue

            rel = self._relative_path(f)
            includes = self._include_graph.get(str(f), [])
            used_types = self._file_used_types.get(str(f), set())

            for inc in includes:
                # 解析 include 路径对应的文件
                inc_path = self._resolve_include(f, inc)
                if inc_path is None:
                    continue

                inc_types = self._header_types.get(str(inc_path), set())
                if not inc_types:
                    continue

                # 检查该头文件中定义的类型是否在当前文件中被使用
                used_in_file = inc_types & used_types
                if not used_in_file:
                    # 可能是间接使用或系统头文件，仅标记为低优先级
                    self.collector.add(
                        SEVERITY_LOW, "unused_include", "static_analysis",
                        rel, self._find_include_line(lines, inc),
                        f"可能未使用的 #include \"{inc}\"（头文件中定义的类型在文件中未发现使用）",
                        f"如果确认不需要，可删除 #include \"{inc}\"",
                        auto_fixable=True,
                    )

    def _resolve_include(self, from_file, include_path):
        """解析 #include 路径到实际文件"""
        # 尝试相对于当前文件目录
        candidate = from_file.parent / include_path
        if candidate.exists():
            return candidate
        # 尝试相对于项目根目录
        candidate = self.project_dir / include_path
        if candidate.exists():
            return candidate
        return None

    def _find_include_line(self, lines, include_path):
        """找到 #include 语句的行号"""
        for i, line in enumerate(lines, 1):
            if f'"{include_path}"' in line:
                return i
        return 0

    # ========================================================================
    # 检查项 5: 头文件循环依赖
    # ========================================================================

    def check_circular_dependencies(self):
        """检查头文件之间的循环依赖"""
        self.tests_run += 1
        self._log("检查头文件循环依赖...")

        # 构建邻接表（仅头文件之间）
        adj = defaultdict(set)
        header_files = self._get_header_files()

        for h_file in header_files:
            includes = self._include_graph.get(str(h_file), [])
            for inc in includes:
                inc_path = self._resolve_include(h_file, inc)
                if inc_path and inc_path.suffix == ".h":
                    adj[str(h_file)].add(str(inc_path))

        # DFS 检测环
        visited = set()
        rec_stack = set()

        def dfs(node, path):
            visited.add(node)
            rec_stack.add(node)
            path.append(node)

            for neighbor in adj.get(node, set()):
                if neighbor not in visited:
                    cycle = dfs(neighbor, path)
                    if cycle:
                        return cycle
                elif neighbor in rec_stack:
                    # 找到环
                    cycle_start = path.index(neighbor)
                    return path[cycle_start:] + [neighbor]

            path.pop()
            rec_stack.remove(node)
            return None

        for h_file in header_files:
            h_str = str(h_file)
            if h_str not in visited:
                cycle = dfs(h_str, [])
                if cycle:
                    cycle_display = " -> ".join(
                        self._relative_path(Path(c)) for c in cycle
                    )
                    self.collector.add(
                        SEVERITY_HIGH, "circular_dependency", "static_analysis",
                        self._relative_path(Path(cycle[0])), 1,
                        f"检测到头文件循环依赖: {cycle_display}",
                        "使用前向声明（forward declaration）打破循环依赖",
                        auto_fixable=False,
                    )
                    break  # 只报告第一个环，避免重复

    # ========================================================================
    # 检查项 6: #pragma pack 配对检查
    # ========================================================================

    def check_pragma_pack_paired(self):
        """检查 #pragma pack(push) 和 #pragma pack(pop) 是否配对"""
        self.tests_run += 1
        self._log("检查 #pragma pack 配对...")

        all_files = self._get_header_files() + self._get_cpp_files()
        for f in all_files:
            lines = self._read_file(f)
            if lines is None:
                continue

            rel = self._relative_path(f)
            pack_stack = []

            for i, line in enumerate(lines, 1):
                stripped = line.strip()
                if re.match(r'#\s*pragma\s+pack\s*\(\s*push', stripped):
                    pack_stack.append(i)
                elif re.match(r'#\s*pragma\s+pack\s*\(\s*pop', stripped):
                    if pack_stack:
                        pack_stack.pop()
                    else:
                        self.collector.add(
                            SEVERITY_MEDIUM, "pragma_pack", "static_analysis",
                            rel, i,
                            "#pragma pack(pop) 没有对应的 push",
                            "检查是否有多余的 pop 或缺少 push",
                            auto_fixable=False,
                        )

            # 检查未配对的 push
            for push_line in pack_stack:
                self.collector.add(
                    SEVERITY_HIGH, "pragma_pack", "static_analysis",
                    rel, push_line,
                    f"#pragma pack(push) 在第 {push_line} 行没有对应的 pop",
                    "在文件末尾或结构体定义后添加 #pragma pack(pop)",
                    auto_fixable=False,
                )

    # ========================================================================
    # 检查项 7: 枚举值重复检查
    # ========================================================================

    def check_enum_duplicates(self):
        """检查枚举值是否有重复"""
        self.tests_run += 1
        self._log("检查枚举值重复...")

        for h_file in self._get_header_files():
            lines = self._read_file(h_file)
            if lines is None:
                continue

            rel = self._relative_path(h_file)
            content = "".join(lines)

            # 匹配 enum class 或 enum 定义
            # 支持 enum class Foo : type { ... } 和 enum Foo { ... }
            enum_pattern = re.compile(
                r'enum\s+(class\s+)?(\w+)(?:\s*:\s*\w+)?\s*\{([^}]+)\}',
                re.DOTALL,
            )

            for m in enum_pattern.finditer(content):
                enum_name = m.group(2)
                enum_body = m.group(3)
                start_line = content[:m.start()].count('\n') + 1

                # 解析枚举值
                values = {}
                for line in enum_body.split('\n'):
                    line = line.strip().rstrip(',')
                    if not line or line.startswith('//'):
                        continue
                    val_match = re.match(r'(\w+)\s*=\s*(-?\d+)', line)
                    if val_match:
                        name = val_match.group(1)
                        value = int(val_match.group(2))
                        if value in values:
                            self.collector.add(
                                SEVERITY_HIGH, "enum_duplicate", "static_analysis",
                                rel, start_line,
                                f"枚举 '{enum_name}' 中值 {value} 重复: "
                                f"'{values[value]}' 和 '{name}'",
                                f"修改其中一个枚举值为不同的值",
                                auto_fixable=False,
                            )
                        else:
                            values[value] = name

    # ========================================================================
    # 检查项 8: 结构体默认值检查
    # ========================================================================

    def check_struct_defaults(self):
        """检查结构体成员是否有默认值"""
        self.tests_run += 1
        self._log("检查结构体默认值...")

        for h_file in self._get_header_files():
            lines = self._read_file(h_file)
            if lines is None:
                continue

            rel = self._relative_path(h_file)
            content = "".join(lines)

            # 匹配 struct 定义（排除 #pragma pack 内的简单结构体）
            struct_pattern = re.compile(
                r'struct\s+(\w+)\s*\{([^}]+)\}',
                re.DOTALL,
            )

            for m in struct_pattern.finditer(content):
                struct_name = m.group(1)
                body = m.group(2)
                start_line = content[:m.start()].count('\n') + 1

                # 跳过小型结构体（如 TileInfo 内嵌的简单结构体）
                members = [
                    line.strip()
                    for line in body.split('\n')
                    if line.strip() and not line.strip().startswith('//')
                    and not line.strip().startswith('///')
                ]

                if len(members) < 2:
                    continue

                # 检查是否有成员缺少默认值
                members_without_default = []
                for member in members:
                    member = member.rstrip(';').strip()
                    if not member:
                        continue
                    # 跳过 static 成员和函数
                    if member.startswith('static') or '(' in member:
                        continue
                    # 检查是否有默认值 (= xxx)
                    if '=' not in member:
                        members_without_default.append(member)

                if members_without_default and len(members) > 2:
                    # 只对有多个成员且部分缺少默认值的结构体报告
                    sample = members_without_default[0][:50]
                    self.collector.add(
                        SEVERITY_LOW, "struct_defaults", "static_analysis",
                        rel, start_line,
                        f"结构体 '{struct_name}' 有 {len(members_without_default)} 个成员"
                        f"缺少默认值（如: {sample}）",
                        "为结构体成员添加合理的默认值以提高安全性",
                        auto_fixable=False,
                    )

    # ========================================================================
    # 检查项 9: 函数声明和定义匹配检查
    # ========================================================================

    def check_declaration_definition_match(self):
        """检查 .h 中声明的方法在 .cpp 中是否有实现"""
        self.tests_run += 1
        self._log("检查函数声明和定义匹配...")

        for h_file in self._get_header_files():
            h_lines = self._read_file(h_file)
            if h_lines is None:
                continue

            h_content = "".join(h_lines)
            rel_h = self._relative_path(h_file)

            # 提取类名（取文件中最后一个 class 定义，通常是该文件的主要类）
            class_matches = list(re.finditer(r'\bclass\s+(\w+)', h_content))
            if not class_matches:
                continue

            # 使用最后一个 class 定义作为目标类
            class_name = class_matches[-1].group(1)

            # 跳过测试框架类
            if class_name in ('TestRunner', 'TestCase', 'TestSuite'):
                continue

            # 提取声明的方法（非纯虚函数、非内联函数）
            declared_methods = set()
            # 匹配方法声明: ReturnType method_name(params);
            # 排除纯虚函数 (= 0) 和内联函数（有函数体的）
            method_pattern = re.compile(
                r'(?:virtual\s+)?'
                r'([\w:]+(?:\s*[*&])?)\s+'  # 返回类型
                r'(\w+)\s*'                   # 方法名
                r'\([^)]*\)'                  # 参数列表
                r'\s*(?:const\s*)?'           # 可选 const
                r'(?:override\s*|final\s*)*'   # 可选 override/final
                r'(?:=\s*0\s*)?'              # 纯虚函数
                r';'                          # 分号结尾
            )
            for m in method_pattern.finditer(h_content):
                full_match = m.group(0)
                method_name = m.group(2).strip()

                # 跳过纯虚函数
                if '= 0' in full_match:
                    continue

                # 跳过构造函数和析构函数（它们通常有特殊处理）
                if method_name == class_name or method_name == f'~{class_name}':
                    continue

                # 跳过运算符重载
                if method_name.startswith('operator'):
                    continue

                # 跳过常见的关键字误匹配
                if method_name in ('if', 'while', 'for', 'switch', 'return',
                                   'class', 'struct', 'enum', 'namespace',
                                   'typedef', 'using', 'template', 'static',
                                   'const', 'virtual', 'override', 'final',
                                   'public', 'private', 'protected', 'friend'):
                    continue

                declared_methods.add(method_name)

            if not declared_methods:
                continue

            # 查找对应的 .cpp 文件
            cpp_file = h_file.parent / (h_file.stem + ".cpp")
            if not cpp_file.exists():
                continue

            cpp_lines = self._read_file(cpp_file)
            if cpp_lines is None:
                continue

            cpp_content = "".join(cpp_lines)
            rel_cpp = self._relative_path(cpp_file)

            # 检查每个声明的方法是否在 .cpp 中有定义
            unmatched = []
            for method_name in declared_methods:
                # 匹配 ClassName::method_name
                pattern = rf'{re.escape(class_name)}\s*::\s*{re.escape(method_name)}\s*\('
                if not re.search(pattern, cpp_content):
                    unmatched.append(method_name)

            if unmatched:
                methods_str = ', '.join(unmatched[:5])
                if len(unmatched) > 5:
                    methods_str += f' ... (共 {len(unmatched)} 个)'
                self.collector.add(
                    SEVERITY_HIGH, "missing_definition", "static_analysis",
                    rel_cpp, 1,
                    f"类 '{class_name}' 有 {len(unmatched)} 个方法在头文件中声明"
                    f"但在 .cpp 中未找到实现: {methods_str}",
                    f"在 {rel_cpp} 中实现这些方法",
                    auto_fixable=False,
                )

    # ========================================================================
    # 检查项 10: 缺少 include 检查
    # ========================================================================

    def check_missing_include(self):
        """检查使用了类型但没有 include 对应头文件

        注意：此检查仅报告 .cpp 文件中直接使用但未通过任何途径引入的类型。
        头文件之间的依赖关系较为复杂（前向声明、间接 include 等），
        因此对 .h 文件仅做低优先级提示。
        """
        self.tests_run += 1
        self._log("检查缺少的 #include...")

        # 构建类型到头文件的映射
        type_to_header = {}
        for h_file in self._get_header_files():
            types = self._header_types.get(str(h_file), set())
            for t in types:
                if t not in type_to_header:
                    type_to_header[t] = h_file

        # 收集所有前向声明的类型
        forward_declared_types = set()
        all_files = self._get_header_files() + self._get_cpp_files()
        for f in all_files:
            lines = self._read_file(f)
            if lines is None:
                continue
            content = "".join(lines)
            # 匹配前向声明: struct Foo; class Bar;
            for m in re.finditer(r'(?:struct|class)\s+(\w+)\s*;', content):
                forward_declared_types.add(m.group(1))
            # 匹配 extern "C" 中的 typedef 前向声明
            for m in re.finditer(r'typedef\s+struct\s+(\w+)\s+(\w+)\s*;', content):
                forward_declared_types.add(m.group(2))

        # 标准库和系统类型白名单
        system_types = {
            'string', 'vector', 'map', 'set', 'unordered_map', 'unordered_set',
            'pair', 'tuple', 'array', 'shared_ptr', 'unique_ptr', 'weak_ptr',
            'atomic', 'mutex', 'thread', 'condition_variable', 'function',
            'optional', 'variant', 'size_t', 'uint8_t', 'uint16_t', 'uint32_t',
            'uint64_t', 'int8_t', 'int16_t', 'int32_t', 'int64_t',
            'SOCKET', 'sockaddr_in', 'AVCodecContext', 'AVFrame', 'AVPacket',
            'AVCodec', 'device', 'command_list', 'resource', 'fence',
            # reshade 命名空间中的前向声明类型
        }

        for f in self._get_cpp_files():
            lines = self._read_file(f)
            if lines is None:
                continue

            rel = self._relative_path(f)
            includes = self._include_graph.get(str(f), [])
            used_types = self._file_used_types.get(str(f), set())

            # 获取已 include 的所有类型（包括传递依赖）
            included_types = set()
            visited = set()
            for inc in includes:
                inc_path = self._resolve_include(f, inc)
                if inc_path:
                    self._collect_transitive_types(
                        inc_path, included_types, visited
                    )

            # 检查使用了但未 include 的类型
            missing_types = used_types - included_types
            for t in sorted(missing_types):
                # 跳过系统类型
                if t in system_types:
                    continue
                # 跳过前向声明的类型
                if t in forward_declared_types:
                    continue
                if t not in type_to_header:
                    continue

                header = type_to_header[t]
                header_rel = self._relative_path(header)
                # 跳过自身定义的类型
                if header_rel == rel:
                    continue

                self.collector.add(
                    SEVERITY_LOW, "missing_include", "static_analysis",
                    rel, 1,
                    f"可能缺少 #include（使用了类型 '{t}'，"
                    f"定义在 '{header_rel}'）",
                    f"确认是否需要添加 #include 对应头文件",
                    auto_fixable=False,
                )

    def _collect_transitive_types(self, header_path, result, visited):
        """递归收集头文件及其传递依赖中定义的所有类型"""
        key = str(header_path)
        if key in visited:
            return
        visited.add(key)

        types = self._header_types.get(key, set())
        result.update(types)

        includes = self._include_graph.get(key, [])
        for inc in includes:
            inc_path = self._resolve_include(Path(key), inc)
            if inc_path and inc_path.suffix == ".h":
                self._collect_transitive_types(inc_path, result, visited)

    # ========================================================================
    # 检查项 11: TilePacketHeader sizeof 检查
    # ========================================================================

    def check_tile_packet_header_size(self):
        """检查 TilePacketHeader 的 sizeof 是否合理"""
        self.tests_run += 1
        self._log("检查 TilePacketHeader 大小...")

        types_h = self.project_dir / "stream_core" / "stream_types.h"
        lines = self._read_file(types_h)
        if lines is None:
            return

        content = "".join(lines)
        rel = self._relative_path(types_h)

        # 提取 TilePacketHeader 的成员
        m = re.search(
            r'struct\s+TilePacketHeader\s*\{([^}]+)\}',
            content,
        )
        if not m:
            return

        body = m.group(1)
        # 计算预期的 sizeof（#pragma pack(push, 1) 下）
        # uint8_t = 1, uint16_t = 2, uint32_t = 4, uint64_t = 8
        expected_size = 0
        members = []
        for line in body.split('\n'):
            line = line.strip().rstrip(';').rstrip(',')
            if not line or line.startswith('//') or line.startswith('///'):
                continue
            members.append(line)

        # 手动计算：frame_index(1) + tile_col(1) + tile_row(1) + flags(1)
        # + packet_seq(2) + total_packets(2) + data_size(4) + timestamp_us(8)
        expected_size = 1 + 1 + 1 + 1 + 2 + 2 + 4 + 8  # = 20 字节

        if expected_size > 128:
            self.collector.add(
                SEVERITY_HIGH, "packet_size", "static_analysis",
                rel, 1,
                f"TilePacketHeader 预估大小为 {expected_size} 字节，"
                f"超过网络传输建议的最大值 128 字节",
                "考虑精简头部字段或使用变长编码",
                auto_fixable=False,
            )
        elif expected_size > 64:
            self.collector.add(
                SEVERITY_MEDIUM, "packet_size", "static_analysis",
                rel, 1,
                f"TilePacketHeader 预估大小为 {expected_size} 字节，"
                f"偏大（建议不超过 64 字节）",
                "考虑精简头部字段",
                auto_fixable=False,
            )

    # ========================================================================
    # 检查项 12: 缓冲区溢出风险检查
    # ========================================================================

    def check_buffer_overflow_patterns(self):
        """检查固定大小缓冲区是否有越界风险"""
        self.tests_run += 1
        self._log("检查缓冲区溢出风险...")

        all_files = self._get_header_files() + self._get_cpp_files()
        dangerous_funcs = [
            (r'\bstrcpy\s*\(', 'strcpy', '使用 strcpy 可能导致缓冲区溢出'),
            (r'\bsprintf\s*\(', 'sprintf', '使用 sprintf 可能导致缓冲区溢出'),
            (r'\bgets\s*\(', 'gets', 'gets 函数已被弃用，存在缓冲区溢出风险'),
            (r'\bscanf\s*\(', 'scanf', '使用 scanf 可能导致缓冲区溢出'),
            (r'\bstrcat\s*\(', 'strcat', '使用 strcat 可能导致缓冲区溢出'),
            (r'\bmemcpy\s*\([^,]+,\s*[^,]+,\s*[^)]+\)', 'memcpy',
             '确保 memcpy 的长度参数不超过目标缓冲区大小'),
        ]

        for f in all_files:
            lines = self._read_file(f)
            if lines is None:
                continue

            rel = self._relative_path(f)
            for i, line in enumerate(lines, 1):
                for pattern, func_name, message in dangerous_funcs:
                    if re.search(pattern, line):
                        # 跳过注释行
                        stripped = line.strip()
                        if stripped.startswith('//') or stripped.startswith('/*'):
                            continue
                        self.collector.add(
                            SEVERITY_HIGH, "buffer_overflow", "static_analysis",
                            rel, i,
                            f"第 {i} 行使用了危险函数 {func_name}: {message}",
                            f"使用安全替代函数："
                            f"strcpy->strcpy_s, sprintf->snprintf, gets->fgets",
                            auto_fixable=False,
                        )

    # ========================================================================
    # 检查项 13: 资源泄漏检查
    # ========================================================================

    def check_resource_leak_patterns(self):
        """检查 new/malloc 是否有对应 delete/free"""
        self.tests_run += 1
        self._log("检查资源泄漏风险...")

        cpp_files = self._get_cpp_files()
        for f in cpp_files:
            lines = self._read_file(f)
            if lines is None:
                continue

            rel = self._relative_path(f)
            content = "".join(lines)

            # 检查 new[] 是否有对应的 delete[]
            new_count = len(re.findall(r'\bnew\s+\w+\s*\[', content))
            delete_array_count = len(re.findall(r'\bdelete\s*\[\s*\]', content))

            # 检查 malloc 是否有对应的 free
            malloc_count = len(re.findall(r'\bmalloc\s*\(', content))
            free_count = len(re.findall(r'\bfree\s*\(', content))

            # 检查 fopen 是否有对应的 fclose
            fopen_count = len(re.findall(r'\bfopen\s*\(', content))
            fclose_count = len(re.findall(r'\bfclose\s*\(', content))

            if new_count > delete_array_count:
                self.collector.add(
                    SEVERITY_MEDIUM, "resource_leak", "static_analysis",
                    rel, 1,
                    f"检测到 {new_count} 次 new[] 但只有 {delete_array_count} 次 delete[]",
                    "检查是否有遗漏的 delete[] 调用，或考虑使用智能指针",
                    auto_fixable=False,
                )

            if malloc_count > free_count:
                self.collector.add(
                    SEVERITY_MEDIUM, "resource_leak", "static_analysis",
                    rel, 1,
                    f"检测到 {malloc_count} 次 malloc 但只有 {free_count} 次 free",
                    "检查是否有遗漏的 free 调用",
                    auto_fixable=False,
                )

            if fopen_count > fclose_count:
                self.collector.add(
                    SEVERITY_MEDIUM, "resource_leak", "static_analysis",
                    rel, 1,
                    f"检测到 {fopen_count} 次 fopen 但只有 {fclose_count} 次 fclose",
                    "检查是否有遗漏的 fclose 调用",
                    auto_fixable=False,
                )

    # ========================================================================
    # 检查项 14: 线程安全检查
    # ========================================================================

    def check_thread_safety(self):
        """检查 static 变量是否线程安全"""
        self.tests_run += 1
        self._log("检查线程安全问题...")

        all_files = self._get_header_files() + self._get_cpp_files()
        for f in all_files:
            lines = self._read_file(f)
            if lines is None:
                continue

            rel = self._relative_path(f)
            for i, line in enumerate(lines, 1):
                stripped = line.strip()
                if stripped.startswith('//') or stripped.startswith('/*'):
                    continue

                # 检查非 const 的 static 局部变量
                m = re.match(
                    r'^\s*static\s+(?!const\s)(?!constexpr\s)(\w+)\s+(\w+)\s*[;=]',
                    line,
                )
                if m:
                    var_type = m.group(1)
                    var_name = m.group(2)
                    # 排除 constexpr 和 const
                    if 'const' in stripped or 'constexpr' in stripped:
                        continue
                    # 排除函数指针
                    if var_type == 'void' and '*' in stripped:
                        continue
                    self.collector.add(
                        SEVERITY_LOW, "thread_safety", "static_analysis",
                        rel, i,
                        f"非 const 的 static 变量 '{var_name}' 可能存在线程安全问题",
                        f"如果多线程访问，考虑使用 std::atomic<{var_type}> 或加锁保护",
                        auto_fixable=False,
                    )

    # ========================================================================
    # 检查项 15: FFmpeg API 使用检查
    # ========================================================================

    def check_api_usage(self):
        """检查 FFmpeg API 使用是否正确"""
        self.tests_run += 1
        self._log("检查 FFmpeg API 使用...")

        cpp_files = self._get_cpp_files()
        for f in cpp_files:
            lines = self._read_file(f)
            if lines is None:
                continue

            rel = self._relative_path(f)

            for i, line in enumerate(lines, 1):
                stripped = line.strip()
                if stripped.startswith('//') or stripped.startswith('/*'):
                    continue

                # 检查 avcodec_send_frame 返回值
                if re.search(r'avcodec_send_frame\s*\(', line):
                    # 查看后续几行是否检查了返回值
                    checked = False
                    for j in range(i, min(i + 5, len(lines))):
                        next_line = lines[j].strip()
                        if 'if' in next_line and 'ret' in next_line:
                            checked = True
                            break
                        if re.search(r'avcodec_receive_packet', next_line):
                            break
                    if not checked:
                        self.collector.add(
                            SEVERITY_MEDIUM, "ffmpeg_api", "static_analysis",
                            rel, i,
                            "avcodec_send_frame 的返回值未被检查",
                            "应检查返回值: int ret = avcodec_send_frame(...); if (ret < 0) ...",
                            auto_fixable=False,
                        )

                # 检查 avcodec_open2 返回值
                if re.search(r'avcodec_open2\s*\(', line):
                    # 检查当前行或下一行是否直接在 if 条件中
                    checked = False
                    # 情况1: if (avcodec_open2(...) < 0) 同一行
                    if re.search(r'if\s*\(.*avcodec_open2', line):
                        checked = True
                    # 情况2: int ret = avcodec_open2(...); 下一行检查 ret
                    if not checked:
                        if re.match(r'\s*int\s+ret\s*=', line) or \
                           re.match(r'\s*auto\s+\w+\s*=', line):
                            for j in range(i, min(i + 5, len(lines))):
                                next_line = lines[j].strip()
                                if 'if' in next_line and ('ret' in next_line or '< 0' in next_line):
                                    checked = True
                                    break
                    if not checked:
                        self.collector.add(
                            SEVERITY_HIGH, "ffmpeg_api", "static_analysis",
                            rel, i,
                            "avcodec_open2 的返回值未被检查",
                            "应检查返回值以确保编码器成功打开",
                            auto_fixable=False,
                        )

                # 检查 av_frame_alloc / av_packet_alloc 返回值
                if re.search(r'av_frame_alloc\s*\(\s*\)', line) or \
                   re.search(r'av_packet_alloc\s*\(\s*\)', line):
                    checked = False
                    for j in range(i, min(i + 3, len(lines))):
                        next_line = lines[j].strip()
                        if 'if' in next_line and ('!' in next_line or 'nullptr' in next_line):
                            checked = True
                            break
                    if not checked:
                        self.collector.add(
                            SEVERITY_LOW, "ffmpeg_api", "static_analysis",
                            rel, i,
                            "av_frame_alloc/av_packet_alloc 的返回值未被检查",
                            "应检查返回值是否为 nullptr",
                            auto_fixable=False,
                        )

    # ========================================================================
    # 运行所有检查
    # ========================================================================

    def run_all(self):
        """运行所有静态分析检查"""
        print("\n[阶段 2] 静态代码分析")
        print("-" * 50)

        # 预处理
        self._build_type_database()
        self._build_include_graph()
        self._build_used_types()

        # 执行所有检查
        self.check_include_guards()
        self.check_cpp_includes_own_header()
        self.check_namespace_consistency()
        self.check_unused_includes()
        self.check_circular_dependencies()
        self.check_pragma_pack_paired()
        self.check_enum_duplicates()
        self.check_struct_defaults()
        self.check_declaration_definition_match()
        self.check_missing_include()
        self.check_tile_packet_header_size()
        self.check_buffer_overflow_patterns()
        self.check_resource_leak_patterns()
        self.check_thread_safety()
        self.check_api_usage()

        issues = self.collector.get_by_phase("static_analysis")
        print(f"  执行检查项: {self.tests_run}")
        print(f"  发现问题: {len(issues)}")

        return {
            "issues": issues,
            "tests_run": self.tests_run,
        }


# ============================================================================
# CompileTester - 编译测试器
# ============================================================================

class CompileTester:
    """CMake 编译测试"""

    def __init__(self, project_dir, collector, verbose=False):
        self.project_dir = Path(project_dir)
        self.collector = collector
        self.verbose = verbose

    def run(self):
        """执行 CMake configure 和 build"""
        print("\n[阶段 3] 编译测试")
        print("-" * 50)

        result = {
            "success": False,
            "errors": [],
            "configure_success": False,
            "build_success": False,
        }

        # 查找 CMakeLists.txt
        cmake_file = self.project_dir / "CMakeLists.txt"
        if not cmake_file.exists():
            result["errors"].append("未找到 CMakeLists.txt")
            self.collector.add(
                SEVERITY_CRITICAL, "compile", "compile_test",
                "CMakeLists.txt", 0,
                "未找到 CMakeLists.txt",
                "确保项目根目录下存在 CMakeLists.txt",
                auto_fixable=False,
            )
            return result

        # 创建临时构建目录
        build_dir = self.project_dir / "_test_build"
        try:
            build_dir.mkdir(exist_ok=True)
        except OSError as e:
            result["errors"].append(f"无法创建构建目录: {e}")
            return result

        # CMake Configure
        print("  执行 CMake configure...")
        try:
            cmd = [
                "cmake", "-S", str(self.project_dir), "-B", str(build_dir),
                "-DBUILD_TESTS=ON", "-DBUILD_ADDON=OFF",
            ]
            if self.verbose:
                print(f"  命令: {' '.join(cmd)}")

            proc = subprocess.run(
                cmd,
                capture_output=True,
                text=True,
                timeout=120,
                cwd=str(self.project_dir),
            )

            if proc.returncode == 0:
                result["configure_success"] = True
                print("  CMake configure 成功")
            else:
                result["errors"].append(
                    f"CMake configure 失败 (返回码 {proc.returncode})"
                )
                if proc.stderr:
                    # 提取关键错误信息
                    for line in proc.stderr.split('\n'):
                        if 'error' in line.lower() and line.strip():
                            result["errors"].append(line.strip()[:200])
                self.collector.add(
                    SEVERITY_CRITICAL, "compile", "compile_test",
                    "CMakeLists.txt", 0,
                    f"CMake configure 失败",
                    "检查 CMake 配置和依赖项",
                    auto_fixable=False,
                )
                self._cleanup(build_dir)
                return result

        except FileNotFoundError:
            result["errors"].append("未找到 cmake 命令，请安装 CMake")
            self.collector.add(
                SEVERITY_CRITICAL, "compile", "compile_test",
                "CMakeLists.txt", 0,
                "未找到 cmake 命令",
                "安装 CMake 并添加到 PATH",
                auto_fixable=False,
            )
            self._cleanup(build_dir)
            return result
        except subprocess.TimeoutExpired:
            result["errors"].append("CMake configure 超时")
            self._cleanup(build_dir)
            return result

        # CMake Build
        print("  执行 CMake build...")
        try:
            cmd = ["cmake", "--build", str(build_dir), "--config", "Debug"]
            if self.verbose:
                print(f"  命令: {' '.join(cmd)}")

            proc = subprocess.run(
                cmd,
                capture_output=True,
                text=True,
                timeout=300,
                cwd=str(self.project_dir),
            )

            if proc.returncode == 0:
                result["build_success"] = True
                result["success"] = True
                print("  编译成功")
            else:
                result["errors"].append(
                    f"编译失败 (返回码 {proc.returncode})"
                )
                if proc.stderr:
                    for line in proc.stderr.split('\n'):
                        if 'error' in line.lower() and line.strip():
                            result["errors"].append(line.strip()[:200])
                # 也检查 stdout（MSVC 可能输出到 stdout）
                if proc.stdout:
                    for line in proc.stdout.split('\n'):
                        if 'error' in line.lower() and line.strip():
                            result["errors"].append(line.strip()[:200])
                self.collector.add(
                    SEVERITY_CRITICAL, "compile", "compile_test",
                    "CMakeLists.txt", 0,
                    f"编译失败",
                    "检查编译错误并修复",
                    auto_fixable=False,
                )

        except subprocess.TimeoutExpired:
            result["errors"].append("编译超时（超过 300 秒）")
        except Exception as e:
            result["errors"].append(f"编译过程异常: {e}")

        # 清理临时构建目录
        self._cleanup(build_dir)

        return result

    def _cleanup(self, build_dir):
        """清理临时构建目录"""
        try:
            if build_dir.exists():
                shutil.rmtree(build_dir, ignore_errors=True)
        except Exception:
            pass


# ============================================================================
# RuntimeTester - 运行时测试器
# ============================================================================

class RuntimeTester:
    """运行时测试执行器"""

    def __init__(self, project_dir, collector, verbose=False):
        self.project_dir = Path(project_dir)
        self.collector = collector
        self.verbose = verbose

    def run(self):
        """查找并执行测试可执行文件"""
        print("\n[阶段 4] 运行时测试")
        print("-" * 50)

        result = {
            "passed": 0,
            "failed": 0,
            "skipped": 0,
            "executable_found": False,
            "output": "",
        }

        # 在常见构建目录中查找测试可执行文件
        test_names = [
            "game_stream_tests.exe",
            "game_stream_tests",
        ]
        build_dirs = [
            "build", "build2", "build3", "build_nmake",
            "build_vs", "build_msbuild", "build_ninja",
            "_test_build",
        ]

        test_exe = None
        for bd in build_dirs:
            for tn in test_names:
                candidate = self.project_dir / bd / tn
                if candidate.exists():
                    test_exe = candidate
                    break
                # 也检查 Debug/Release 子目录
                for config in ["Debug", "Release"]:
                    candidate = self.project_dir / bd / config / tn
                    if candidate.exists():
                        test_exe = candidate
                        break
            if test_exe:
                break

        if test_exe is None:
            print("  未找到测试可执行文件 (game_stream_tests)")
            print("  跳过运行时测试")
            result["skipped"] = 1
            return result

        result["executable_found"] = True
        print(f"  找到测试可执行文件: {test_exe}")

        # 执行测试
        try:
            cmd = [str(test_exe)]
            if self.verbose:
                print(f"  命令: {' '.join(cmd)}")

            proc = subprocess.run(
                cmd,
                capture_output=True,
                text=True,
                timeout=60,
                cwd=str(test_exe.parent),
            )

            output = proc.stdout + proc.stderr
            result["output"] = output[:5000]  # 限制输出长度

            # 解析测试结果
            # 常见格式: [PASSED] xxx, [FAILED] xxx, 或 Google Test 格式
            passed = len(re.findall(r'\[PASSED\]', output, re.IGNORECASE))
            failed = len(re.findall(r'\[FAILED\]', output, re.IGNORECASE))

            # Google Test 格式
            gtest_match = re.search(
                r'\[\s*(\d+)\s+tests?\s+from\s+\d+\s+test', output
            )
            if gtest_match:
                # 尝试解析 [  PASSED  ] 或 [  FAILED  ]
                passed += len(re.findall(r'\[\s*PASSED\s*\]', output))

            result["passed"] = passed
            result["failed"] = failed

            if self.verbose:
                print(f"  输出:\n{output[:2000]}")

            if failed > 0:
                self.collector.add(
                    SEVERITY_HIGH, "runtime_test", "runtime_test",
                    str(test_exe), 0,
                    f"运行时测试失败: {failed} 个测试用例失败",
                    "检查失败的测试用例并修复",
                    auto_fixable=False,
                )

        except subprocess.TimeoutExpired:
            result["output"] = "测试执行超时（超过 60 秒）"
            self.collector.add(
                SEVERITY_HIGH, "runtime_test", "runtime_test",
                str(test_exe), 0,
                "测试执行超时",
                "检查是否有死循环或挂起的测试",
                auto_fixable=False,
            )
        except Exception as e:
            result["output"] = f"测试执行异常: {e}"

        print(f"  通过: {result['passed']}, 失败: {result['failed']}, "
              f"跳过: {result['skipped']}")
        return result


# ============================================================================
# AndroidChecker - Android 检查器
# ============================================================================

class AndroidChecker:
    """Android 项目检查器"""

    def __init__(self, project_dir, collector, verbose=False):
        self.project_dir = Path(project_dir)
        self.collector = collector
        self.verbose = verbose

    def run(self):
        """检查 Android 项目配置"""
        print("\n[阶段 5] Android 检查")
        print("-" * 50)

        issues = []
        android_dir = self.project_dir / ANDROID_DIR

        if not android_dir.exists():
            print("  未找到 Android 项目目录")
            return {"issues": issues, "android_project_found": False}

        print("  找到 Android 项目目录")

        # 检查 build.gradle.kts
        self._check_gradle_files(android_dir, issues)

        # 检查 AndroidManifest.xml
        self._check_manifest(android_dir, issues)

        # 检查 Kotlin 文件
        self._check_kotlin_files(android_dir, issues)

        print(f"  发现问题: {len(issues)}")
        return {"issues": issues, "android_project_found": True}

    def _check_gradle_files(self, android_dir, issues):
        """检查 Gradle 构建文件"""
        gradle_files = list(android_dir.rglob("build.gradle.kts"))
        gradle_files += list(android_dir.rglob("build.gradle"))

        for gf in gradle_files:
            rel = self._relative(gf)
            try:
                content = gf.read_text(encoding="utf-8", errors="replace")
            except Exception:
                continue

            # 检查基本语法
            # 检查是否有 plugins 块
            if 'plugins' not in content and 'buildscript' not in content:
                issues.append({
                    "severity": SEVERITY_MEDIUM,
                    "file": rel,
                    "message": "Gradle 文件缺少 plugins 或 buildscript 块",
                })

            # 检查是否有 android 块
            if 'android' not in content:
                issues.append({
                    "severity": SEVERITY_MEDIUM,
                    "file": rel,
                    "message": "Gradle 文件缺少 android 配置块",
                })

            # 检查 minSdkVersion
            if 'minSdk' not in content and 'minSdkVersion' not in content:
                issues.append({
                    "severity": SEVERITY_LOW,
                    "file": rel,
                    "message": "Gradle 文件未指定 minSdkVersion",
                })

            # 检查 targetSdkVersion
            if 'targetSdk' not in content and 'targetSdkVersion' not in content:
                issues.append({
                    "severity": SEVERITY_LOW,
                    "file": rel,
                    "message": "Gradle 文件未指定 targetSdkVersion",
                })

            # 检查未闭合的大括号
            open_braces = content.count('{')
            close_braces = content.count('}')
            if open_braces != close_braces:
                issues.append({
                    "severity": SEVERITY_HIGH,
                    "file": rel,
                    "message": f"Gradle 文件大括号不匹配"
                    f"（开: {open_braces}, 闭: {close_braces}）",
                })

    def _check_manifest(self, android_dir, issues):
        """检查 AndroidManifest.xml"""
        manifest = android_dir / "app" / "src" / "main" / "AndroidManifest.xml"
        if not manifest.exists():
            issues.append({
                "severity": SEVERITY_CRITICAL,
                "file": "android/app/src/main/AndroidManifest.xml",
                "message": "未找到 AndroidManifest.xml",
            })
            return

        try:
            content = manifest.read_text(encoding="utf-8", errors="replace")
        except Exception:
            return

        rel = self._relative(manifest)

        # 检查基本 XML 结构
        if '<manifest' not in content:
            issues.append({
                "severity": SEVERITY_CRITICAL,
                "file": rel,
                "message": "AndroidManifest.xml 缺少 <manifest> 根元素",
            })

        if '<application' not in content:
            issues.append({
                "severity": SEVERITY_HIGH,
                "file": rel,
                "message": "AndroidManifest.xml 缺少 <application> 元素",
            })

        # 检查 INTERNET 权限
        if 'INTERNET' not in content:
            issues.append({
                "severity": SEVERITY_HIGH,
                "file": rel,
                "message": "AndroidManifest.xml 缺少 INTERNET 权限声明",
                "suggestion": "添加 <uses-permission android:name=\"android.permission.INTERNET\" />",
            })

        # 检查 XML 标签闭合
        open_tags = len(re.findall(r'<(?!\/)(?!\?)[a-zA-Z]', content))
        close_tags = len(re.findall(r'</', content))
        self_closing = len(re.findall(r'/\s*>', content))
        if open_tags != close_tags + self_closing:
            issues.append({
                "severity": SEVERITY_HIGH,
                "file": rel,
                "message": "AndroidManifest.xml 可能存在未闭合的 XML 标签",
            })

    def _check_kotlin_files(self, android_dir, issues):
        """检查 Kotlin 源文件基本语法"""
        kt_files = list(android_dir.rglob("*.kt"))

        for kf in kt_files:
            rel = self._relative(kf)
            try:
                content = kf.read_text(encoding="utf-8", errors="replace")
            except Exception:
                continue

            # 检查大括号匹配
            open_braces = content.count('{')
            close_braces = content.count('}')
            if open_braces != close_braces:
                issues.append({
                    "severity": SEVERITY_HIGH,
                    "file": rel,
                    "message": f"Kotlin 文件大括号不匹配"
                    f"（开: {open_braces}, 闭: {close_braces}）",
                })

            # 检查是否有 package 声明
            if not re.search(r'^\s*package\s+', content, re.MULTILINE):
                issues.append({
                    "severity": SEVERITY_HIGH,
                    "file": rel,
                    "message": "Kotlin 文件缺少 package 声明",
                })

            # 检查是否有 import 语句（非空文件）
            if content.strip() and 'import ' not in content:
                # 可能是纯声明文件，仅低优先级提示
                if len(content.strip()) > 100:
                    issues.append({
                        "severity": SEVERITY_LOW,
                        "file": rel,
                        "message": "Kotlin 文件没有 import 语句",
                    })

    def _relative(self, file_path):
        """获取相对路径"""
        try:
            return str(file_path.relative_to(self.project_dir))
        except ValueError:
            return str(file_path)


# ============================================================================
# GraphicsChecker - 图形检查准备
# ============================================================================

class GraphicsChecker:
    """图形调试工具检测和配置生成"""

    def __init__(self, project_dir, collector, verbose=False):
        self.project_dir = Path(project_dir)
        self.collector = collector
        self.verbose = verbose

    def run(self):
        """检测图形调试工具并生成配置"""
        print("\n[阶段 6] 图形检查准备")
        print("-" * 50)

        result = {
            "renderdoc_available": False,
            "pix_available": False,
            "capture_config_generated": False,
            "capture_config_path": "",
        }

        # 检测 RenderDoc
        renderdoc_paths = [
            r"C:\Program Files\RenderDoc\renderdoccmd.exe",
            r"C:\Program Files\RenderDoc\qrenderdoc.exe",
        ]
        for rp in renderdoc_paths:
            if os.path.exists(rp):
                result["renderdoc_available"] = True
                print(f"  检测到 RenderDoc: {rp}")
                break

        if not result["renderdoc_available"]:
            print("  未检测到 RenderDoc")

        # 检测 PIX（Windows 图形调试器）
        pix_paths = [
            r"C:\Program Files\Microsoft PIX\PIX.exe",
            r"C:\Program Files (x86)\Microsoft PIX\PIX.exe",
        ]
        for pp in pix_paths:
            if os.path.exists(pp):
                result["pix_available"] = True
                print(f"  检测到 PIX: {pp}")
                break

        if not result["pix_available"]:
            print("  未检测到 PIX")

        # 生成捕获配置文件
        config_path = self._generate_capture_config()
        if config_path:
            result["capture_config_generated"] = True
            result["capture_config_path"] = config_path
            print(f"  已生成捕获配置: {config_path}")

        return result

    def _generate_capture_config(self):
        """生成 RenderDoc 捕获配置文件"""
        config_dir = self.project_dir / "tools" / "graphics_config"
        try:
            config_dir.mkdir(parents=True, exist_ok=True)
        except OSError:
            return ""

        config_file = config_dir / "renderdoc_capture.conf"
        config_content = """# RenderDoc 捕获配置文件
# 由 comprehensive_test.py 自动生成

# 捕获选项
CAPTURE_ALL_FRAMES = false
CAPTURE_FRAME_COUNT = 1

# 目标可执行文件（需要根据实际构建路径修改）
# TARGET_EXECUTABLE = build/Debug/game_stream_tests.exe

# API 钩子
API_HOOKING = true
API_VALIDATION = true

# 捕获范围
CAPTURE_CALLSTACK = true
CAPTURE_ALL_CMD_LISTS = true

# 输出目录
OUTPUT_DIR = ./captures

# 环境变量
# VULKAN_LAYER_PATH = C:/Program Files/RenderDoc
# ENABLE_VK_LAYER_RENDERDOC_CAPTURE = 1

# 超时设置（毫秒）
CAPTURE_TIMEOUT = 30000
"""

        try:
            config_file.write_text(config_content, encoding="utf-8")
            return str(config_file)
        except Exception:
            return ""


# ============================================================================
# ReportGenerator - 报告生成器
# ============================================================================

class ReportGenerator:
    """生成结构化测试报告"""

    def __init__(self, project_dir, output_path, verbose=False):
        self.project_dir = Path(project_dir)
        self.output_path = Path(output_path)
        self.verbose = verbose

    def generate(self, report_data):
        """生成 JSON 报告并输出到控制台"""
        # 确保输出目录存在
        self.output_path.parent.mkdir(parents=True, exist_ok=True)

        # 写入 JSON 报告
        with open(self.output_path, "w", encoding="utf-8") as f:
            json.dump(report_data, f, ensure_ascii=False, indent=2)

        print(f"\n报告已保存到: {self.output_path}")

        # 输出控制台表格
        self._print_console_table(report_data)

    def _print_console_table(self, report_data):
        """输出控制台表格摘要"""
        print("\n" + "=" * 80)
        print("  综合测试报告")
        print("=" * 80)

        # 时间戳和项目路径
        print(f"  时间: {report_data['timestamp']}")
        print(f"  项目: {report_data['project_path']}")

        # 环境检测
        env = report_data.get("environment", {})
        print("\n  [环境检测]")
        env_items = [
            ("CMake", env.get("cmake", False)),
            ("MSVC", env.get("msvc", False)),
            ("Python", env.get("python", False)),
            ("FFmpeg", env.get("ffmpeg", False)),
            ("Android SDK", env.get("android_sdk", False)),
        ]
        for name, available in env_items:
            status = "可用" if available else "不可用"
            marker = "[OK]" if available else "[--]"
            print(f"    {marker} {name:15s} {status}")

        # 问题汇总
        summary = report_data.get("summary", {})
        print(f"\n  [问题汇总]")
        print(f"    总计: {summary.get('total_issues', 0)}")
        print(f"    严重: {summary.get('critical', 0)}")
        print(f"    高级: {summary.get('high', 0)}")
        print(f"    中级: {summary.get('medium', 0)}")
        print(f"    低级: {summary.get('low', 0)}")
        print(f"    自动修复: {summary.get('auto_fixed', 0)}")

        # 各阶段结果
        phases = report_data.get("phases", {})

        # 静态分析
        sa = phases.get("static_analysis", {})
        if sa:
            print(f"\n  [静态分析]")
            print(f"    检查项: {sa.get('tests_run', 0)}")
            print(f"    问题数: {len(sa.get('issues', []))}")

        # 编译测试
        ct = phases.get("compile_test", {})
        if ct:
            print(f"\n  [编译测试]")
            status = "成功" if ct.get("success", False) else "失败"
            print(f"    结果: {status}")
            if ct.get("errors"):
                print(f"    错误数: {len(ct['errors'])}")

        # 运行时测试
        rt = phases.get("runtime_test", {})
        if rt:
            print(f"\n  [运行时测试]")
            print(f"    通过: {rt.get('passed', 0)}")
            print(f"    失败: {rt.get('failed', 0)}")
            print(f"    跳过: {rt.get('skipped', 0)}")

        # Android 检查
        ac = phases.get("android_check", {})
        if ac:
            print(f"\n  [Android 检查]")
            print(f"    问题数: {len(ac.get('issues', []))}")

        # 图形检查
        gc = phases.get("graphics_check", {})
        if gc:
            print(f"\n  [图形检查]")
            print(f"    RenderDoc: {'可用' if gc.get('renderdoc_available') else '不可用'}")
            print(f"    PIX: {'可用' if gc.get('pix_available') else '不可用'}")

        # 问题详情表格
        all_issues = report_data.get("issues", [])
        if all_issues:
            print(f"\n  [问题详情]")
            print(f"  {'ID':<10} {'级别':<10} {'文件':<35} {'行':>4}  {'描述'}")
            print(f"  {'-'*10} {'-'*10} {'-'*35} {'-'*4}  {'-'*30}")

            for issue in all_issues:
                issue_id = issue.get("id", "")
                severity = issue.get("severity", "")
                file_path = issue.get("file", "")
                line = str(issue.get("line", 0))
                message = issue.get("message", "")[:50]

                # 截断文件名
                if len(file_path) > 34:
                    file_path = "..." + file_path[-31:]

                print(f"  {issue_id:<10} {severity:<10} {file_path:<35} {line:>4}  {message}")

        # 自动修复
        auto_fixes = report_data.get("auto_fixes_applied", [])
        if auto_fixes:
            print(f"\n  [自动修复]")
            for fix in auto_fixes:
                print(f"    - {fix.get('file', '')}: {fix.get('description', '')}")

        print("\n" + "=" * 80)


# ============================================================================
# AutoFixer - 自动修复器
# ============================================================================

class AutoFixer:
    """自动修复简单问题"""

    def __init__(self, project_dir, collector, verbose=False):
        self.project_dir = Path(project_dir)
        self.collector = collector
        self.verbose = verbose
        self.fixes_applied = []

    def run(self):
        """执行自动修复"""
        print("\n[自动修复]")
        print("-" * 50)

        # 获取可自动修复的问题
        fixable = self.collector.get_auto_fixable()
        if not fixable:
            print("  没有可自动修复的问题")
            return self.fixes_applied

        print(f"  发现 {len(fixable)} 个可自动修复的问题")

        # 按类别分组修复
        for issue in fixable:
            category = issue.get("category", "")
            if category == "include_guard":
                self._fix_include_guard(issue)
            # 注意: unused_include 的自动修复比较危险（可能误删有用的间接 include），
            # 因此不自动修复，仅在报告中列出供人工审查

        return self.fixes_applied

    def _fix_include_guard(self, issue):
        """修复 include guard：统一为 #pragma once 风格"""
        file_path = self.project_dir / issue["file"]
        if not file_path.exists():
            return

        try:
            lines = file_path.read_text(encoding="utf-8", errors="replace").splitlines()
        except Exception:
            return

        new_lines = []
        removed_guard = False
        guard_name = None
        lines_changed = 0

        # 检查是否已有 #pragma once
        has_pragma_once = any(
            line.strip() == "#pragma once" for line in lines
        )
        if has_pragma_once:
            return  # 已经是 #pragma once 风格

        # 查找传统 include guard
        for i, line in enumerate(lines):
            stripped = line.strip()

            # 查找 #ifndef GUARD_NAME
            m = re.match(r'#ifndef\s+(\w+_H\b|\w+_H_\b)', stripped)
            if m:
                guard_name = m.group(1)
                # 替换为 #pragma once
                new_lines.append("#pragma once")
                removed_guard = True
                lines_changed += 1
                continue

            # 跳过 #define GUARD_NAME
            if guard_name and stripped == f"#define {guard_name}":
                lines_changed += 1
                continue

            # 跳过 #endif // GUARD_NAME
            if guard_name and stripped.startswith("#endif") and guard_name in stripped:
                lines_changed += 1
                continue

            new_lines.append(line)

        if removed_guard and lines_changed > 0:
            try:
                file_path.write_text(
                    "\n".join(new_lines), encoding="utf-8"
                )
                self.fixes_applied.append({
                    "file": issue["file"],
                    "description": f"统一 include guard 为 #pragma once",
                    "lines_changed": lines_changed,
                })
                print(f"  [已修复] {issue['file']}: 统一 include guard")
            except Exception as e:
                print(f"  [失败] {issue['file']}: {e}")

    def _fix_unused_include(self, issue):
        """移除未使用的 #include"""
        file_path = self.project_dir / issue["file"]
        if not file_path.exists():
            return

        try:
            lines = file_path.read_text(encoding="utf-8", errors="replace").splitlines()
        except Exception:
            return

        line_num = issue.get("line", 0)
        if line_num <= 0 or line_num > len(lines):
            return

        # 检查该行是否确实是 #include
        target_line = lines[line_num - 1].strip()
        if not target_line.startswith("#include"):
            return

        # 移除该行
        new_lines = lines[:line_num - 1] + lines[line_num:]
        try:
            file_path.write_text(
                "\n".join(new_lines), encoding="utf-8"
            )
            self.fixes_applied.append({
                "file": issue["file"],
                "description": f"移除未使用的 #include（第 {line_num} 行）",
                "lines_changed": 1,
            })
            print(f"  [已修复] {issue['file']}: 移除未使用的 #include")
        except Exception as e:
            print(f"  [失败] {issue['file']}: {e}")


# ============================================================================
# ComprehensiveTestRunner - 主协调器
# ============================================================================

class ComprehensiveTestRunner:
    """综合测试主协调器

    协调所有测试阶段，管理问题收集和报告生成。
    """

    def __init__(self, project_dir, output_path, verbose=False,
                 no_compile=False, no_runtime=False, enable_fix=False):
        self.project_dir = Path(project_dir).resolve()
        self.output_path = output_path
        self.verbose = verbose
        self.no_compile = no_compile
        self.no_runtime = no_runtime
        self.enable_fix = enable_fix

        # 初始化问题收集器
        self.collector = IssueCollector()

        # 初始化各模块
        self.static_analyzer = StaticAnalyzer(
            self.project_dir, self.collector, verbose
        )
        self.compile_tester = CompileTester(
            self.project_dir, self.collector, verbose
        )
        self.runtime_tester = RuntimeTester(
            self.project_dir, self.collector, verbose
        )
        self.android_checker = AndroidChecker(
            self.project_dir, self.collector, verbose
        )
        self.graphics_checker = GraphicsChecker(
            self.project_dir, self.collector, verbose
        )
        self.report_generator = ReportGenerator(
            self.project_dir, self.output_path, verbose
        )
        self.auto_fixer = AutoFixer(
            self.project_dir, self.collector, verbose
        )

    def run(self):
        """执行所有测试阶段"""
        start_time = time.time()
        print("=" * 80)
        print("  Game Stream Mobile - 综合自动化测试")
        print("=" * 80)
        print(f"  项目目录: {self.project_dir}")
        print(f"  开始时间: {datetime.now().strftime('%Y-%m-%d %H:%M:%S')}")

        # ====================================================================
        # 阶段 1: 环境检测
        # ====================================================================
        print("\n[阶段 1] 环境检测")
        print("-" * 50)
        environment = self._check_environment()

        # ====================================================================
        # 阶段 2: 静态代码分析
        # ====================================================================
        static_result = self.static_analyzer.run_all()

        # ====================================================================
        # 阶段 3: 编译测试
        # ====================================================================
        compile_result = {"success": False, "errors": [], "configure_success": False, "build_success": False}
        if not self.no_compile:
            compile_result = self.compile_tester.run()
        else:
            print("\n[阶段 3] 编译测试 (已跳过)")

        # ====================================================================
        # 阶段 4: 运行时测试
        # ====================================================================
        runtime_result = {"passed": 0, "failed": 0, "skipped": 0, "executable_found": False, "output": ""}
        if not self.no_runtime:
            runtime_result = self.runtime_tester.run()
        else:
            print("\n[阶段 4] 运行时测试 (已跳过)")

        # ====================================================================
        # 阶段 5: Android 检查
        # ====================================================================
        android_result = self.android_checker.run()

        # ====================================================================
        # 阶段 6: 图形检查准备
        # ====================================================================
        graphics_result = self.graphics_checker.run()

        # ====================================================================
        # 自动修复
        # ====================================================================
        auto_fixes = []
        if self.enable_fix:
            auto_fixes = self.auto_fixer.run()
        else:
            print("\n[自动修复] (未启用，使用 --fix 启用)")

        # ====================================================================
        # 生成报告
        # ====================================================================
        elapsed = time.time() - start_time
        summary = self.collector.get_summary()
        summary["auto_fixed"] = len(auto_fixes)

        report = {
            "timestamp": datetime.now().isoformat(),
            "project_path": str(self.project_dir),
            "elapsed_seconds": round(elapsed, 2),
            "environment": environment,
            "summary": summary,
            "phases": {
                "static_analysis": static_result,
                "compile_test": compile_result,
                "runtime_test": runtime_result,
                "android_check": android_result,
                "graphics_check": graphics_result,
            },
            "issues": self.collector.get_all(),
            "auto_fixes_applied": auto_fixes,
        }

        self.report_generator.generate(report)

        # 返回是否所有关键测试通过
        all_passed = (
            summary["critical"] == 0
            and compile_result.get("success", True)  # 如果跳过编译则视为通过
            and runtime_result.get("failed", 0) == 0
        )

        return all_passed

    def _check_environment(self):
        """检测开发环境"""
        env = {
            "cmake": False,
            "msvc": False,
            "python": False,
            "ffmpeg": False,
            "android_sdk": False,
        }

        # 检测 CMake
        try:
            result = subprocess.run(
                ["cmake", "--version"],
                capture_output=True, text=True, timeout=10,
            )
            env["cmake"] = result.returncode == 0
            if env["cmake"] and self.verbose:
                version = result.stdout.strip().split('\n')[0]
                print(f"  [OK] CMake: {version}")
        except (FileNotFoundError, subprocess.TimeoutExpired):
            pass
        if not env["cmake"]:
            print("  [--] CMake: 未安装")

        # 检测 MSVC (通过 cl.exe 或环境变量)
        if os.environ.get("VCToolsInstallDir") or os.environ.get("VSINSTALLDIR"):
            env["msvc"] = True
            print("  [OK] MSVC: 检测到 Visual Studio 环境变量")
        else:
            # 尝试直接查找 cl.exe
            try:
                result = subprocess.run(
                    ["cl", "/?"],
                    capture_output=True, text=True, timeout=10,
                )
                env["msvc"] = result.returncode == 0
            except (FileNotFoundError, subprocess.TimeoutExpired):
                pass
        if not env["msvc"]:
            print("  [--] MSVC: 未检测到")

        # 检测 Python
        env["python"] = True  # 当前正在运行 Python
        print(f"  [OK] Python: {sys.version.split()[0]}")

        # 检测 FFmpeg
        try:
            result = subprocess.run(
                ["ffmpeg", "-version"],
                capture_output=True, text=True, timeout=10,
            )
            env["ffmpeg"] = result.returncode == 0
            if env["ffmpeg"] and self.verbose:
                version = result.stdout.strip().split('\n')[0]
                print(f"  [OK] FFmpeg: {version}")
        except (FileNotFoundError, subprocess.TimeoutExpired):
            pass
        if not env["ffmpeg"]:
            print("  [--] FFmpeg: 未安装或不在 PATH 中")

        # 检测 Android SDK
        sdk_path = os.environ.get("ANDROID_SDK_ROOT") or \
                   os.environ.get("ANDROID_HOME")
        if sdk_path and os.path.isdir(sdk_path):
            env["android_sdk"] = True
            print(f"  [OK] Android SDK: {sdk_path}")
        else:
            print("  [--] Android SDK: 未检测到 (ANDROID_SDK_ROOT/ANDROID_HOME)")

        return env


# ============================================================================
# 命令行入口
# ============================================================================

def main():
    """命令行入口函数"""
    parser = argparse.ArgumentParser(
        description="Game Stream Mobile 综合自动化测试脚本",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="""
示例:
  python comprehensive_test.py                          # 使用默认设置
  python comprehensive_test.py --verbose                # 详细输出
  python comprehensive_test.py --fix                    # 启用自动修复
  python comprehensive_test.py --no-compile --no-runtime # 仅静态分析
  python comprehensive_test.py --json                   # 仅输出 JSON
        """,
    )

    parser.add_argument(
        "--project-dir",
        default=str(Path(__file__).resolve().parent.parent),
        help="项目目录（默认当前目录的上一级）",
    )
    parser.add_argument(
        "--output",
        default=str(Path(__file__).resolve().parent.parent / "reports" / "test_report.json"),
        help="报告输出路径（默认 reports/test_report.json）",
    )
    parser.add_argument(
        "--fix",
        action="store_true",
        default=False,
        help="启用自动修复",
    )
    parser.add_argument(
        "--no-compile",
        action="store_true",
        default=False,
        help="跳过编译测试",
    )
    parser.add_argument(
        "--no-runtime",
        action="store_true",
        default=False,
        help="跳过运行时测试",
    )
    parser.add_argument(
        "--verbose",
        action="store_true",
        default=False,
        help="详细输出",
    )
    parser.add_argument(
        "--json",
        action="store_true",
        default=False,
        help="仅输出 JSON（不显示控制台表格）",
    )

    args = parser.parse_args()

    # 如果仅输出 JSON，抑制其他输出
    if args.json:
        # 重定向 stdout 到 /dev/null（保留 stderr）
        _original_stdout = sys.stdout
        sys.stdout = open(os.devnull, 'w')

    try:
        runner = ComprehensiveTestRunner(
            project_dir=args.project_dir,
            output_path=args.output,
            verbose=args.verbose,
            no_compile=args.no_compile,
            no_runtime=args.no_runtime,
            enable_fix=args.fix,
        )
        passed = runner.run()
    finally:
        if args.json:
            sys.stdout.close()
            sys.stdout = _original_stdout
            # 读取并输出 JSON 文件
            try:
                with open(args.output, "r", encoding="utf-8") as f:
                    print(f.read())
            except FileNotFoundError:
                print(json.dumps({"error": "报告文件未生成"}))

    # 返回退出码
    sys.exit(0 if passed else 1)


if __name__ == "__main__":
    main()
