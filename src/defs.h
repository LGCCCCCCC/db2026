/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#pragma once

// ============================================================================
// 文件头注释（2026 备赛注释工程：仅增加注释，未改动任何代码）
// ----------------------------------------------------------------------------
// 文件作用：全局通用定义。枚举的流输入/输出重载（供 ColMeta 序列化）、
//   Rid（页号 + 槽位，物理行定位）、ColType/Value/Condition/SetClause 等
//   查询基础结构与相关元数据声明的补充。
// ============================================================================

#include <iostream>
#include <map>

// 此处重载了<<操作符，在ColMeta中进行了调用
// 枚举流输出：把枚举按底层整数值写入流（元数据序列化依赖）
template<typename T, typename = typename std::enable_if<std::is_enum<T>::value, T>::type>
std::ostream &operator<<(std::ostream &os, const T &enum_val) {
    os << static_cast<int>(enum_val);
    return os;
}

// 枚举流输入：从流读取整数并转换回枚举（元数据反序列化依赖）
template<typename T, typename = typename std::enable_if<std::is_enum<T>::value, T>::type>
std::istream &operator>>(std::istream &is, T &enum_val) {
    int int_val;
    is >> int_val;
    enum_val = static_cast<T>(int_val);
    return is;
}

// 物理记录定位：页号 + 槽位（全系统唯一标识一行）
struct Rid {
    int page_no;
    int slot_no;

    // 相等判定：页号与槽位均相同
    friend bool operator==(const Rid &x, const Rid &y) {
        return x.page_no == y.page_no && x.slot_no == y.slot_no;
    }

    // 不等判定
    friend bool operator!=(const Rid &x, const Rid &y) { return !(x == y); }

    // 字典序比较：先按页号、再按槽位（作有序容器键用）
    friend bool operator<(const Rid &x, const Rid &y) {
        if (x.page_no != y.page_no) return x.page_no < y.page_no;
        return x.slot_no < y.slot_no;
    }
};

enum ColType {
    TYPE_INT, TYPE_FLOAT, TYPE_STRING
};

// 列类型 → 字符串名称（INT/FLOAT/STRING，desc/show 输出用）
inline std::string coltype2str(ColType type) {
    std::map<ColType, std::string> m = {
            {TYPE_INT,    "INT"},
            {TYPE_FLOAT,  "FLOAT"},
            {TYPE_STRING, "STRING"}
    };
    return m.at(type);
}

// 记录扫描抽象基类：定义游标式遍历协议（next / is_end / rid），
// 顺序扫描（RmScan）与索引扫描（IxScan）均按此接口实现
class RecScan {
public:
    virtual ~RecScan() = default;

    virtual void next() = 0;

    virtual bool is_end() const = 0;

    virtual Rid rid() const = 0;
};
