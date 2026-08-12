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
// 文件头注释（2026 线下功能题备赛专用，仅增加注释，未改动任何代码）
// ----------------------------------------------------------------------------
// 文件作用：系统目录管理器（SmManager）。维护数据库元数据（表 / 索引 / 列），
//   提供建表、删表、建索引、表/索引查找等接口，供 planner / 执行器使用。
//
// 涉及章节（《2026年线下功能题完整修改方案.md》）：
//   第 9 章 视图 —— 在此扩展视图元数据存储与查询（● 必改）
// ============================================================================

#include "index/ix.h"
#include "record/rm_file_handle.h"
#include "sm_defs.h"
#include "sm_meta.h"
#include "common/context.h"

class Context;

// 建表列定义：列名 + 类型 + 长度（create_table 的输入）
struct ColDef {
    std::string name;  // Column name
    ColType type;      // Type of column
    int len;           // Length of column
};

/* 系统管理器，负责元数据管理和DDL语句的执行 */
class SmManager {
   public:
    DbMeta db_;             // 当前打开的数据库的元数据
    std::unordered_map<std::string, std::unique_ptr<RmFileHandle>> fhs_;    // file name -> record file handle, 当前数据库中每张表的数据文件
    std::unordered_map<std::string, std::unique_ptr<IxIndexHandle>> ihs_;   // file name -> index file handle, 当前数据库中每个索引的文件
   private:
    DiskManager* disk_manager_;
    BufferPoolManager* buffer_pool_manager_;
    RmManager* rm_manager_;
    IxManager* ix_manager_;

   public:
    // 构造：注入磁盘/缓冲池/记录/索引四个管理器引用（全局唯一实例）
    SmManager(DiskManager* disk_manager, BufferPoolManager* buffer_pool_manager, RmManager* rm_manager,
              IxManager* ix_manager)
        : disk_manager_(disk_manager),
          buffer_pool_manager_(buffer_pool_manager),
          rm_manager_(rm_manager),
          ix_manager_(ix_manager) {}

    ~SmManager() {}

    // 访问器：缓冲池管理器
    BufferPoolManager* get_bpm() { return buffer_pool_manager_; }

    // 访问器：记录管理器
    RmManager* get_rm_manager() { return rm_manager_; }  

    // 访问器：索引管理器
    IxManager* get_ix_manager() { return ix_manager_; }
    
    // 访问器：磁盘管理器
    DiskManager* get_disk_manager() { return disk_manager_; }
    
    // 刷所有脏页到磁盘（用于静态检查点）
    // 对齐 checkpoint_database_with_gate 的刷盘顺序：先把所有数据页/索引页
    // 落盘（页先），再刷文件头（头后），最后刷元数据——SIGKILL 崩溃不会留下
    // "文件头指向 EOF 之外 / 未初始化结构页" 的中间态（注释：Persist all
    // data and tree pages first so a SIGKILL can never leave the header pointing
    // beyond EOF or at an uninitialized structural page）。
    // 页的刷盘在 BufferPoolManager::flush_all_pages 内先 flush_log_to_disk_until
    // （WAL-before-page），再逐脏页写盘。
    void flush_all_pages() {
        // 1) 所有表数据页
        for (auto& [tab_name, fh] : fhs_) {
            (void)tab_name;
            buffer_pool_manager_->flush_all_pages(fh->GetFd());
        }
        // 2) 所有索引页
        for (auto& [ix_name, ih] : ihs_) {
            (void)ix_name;
            buffer_pool_manager_->flush_all_pages(ih->GetFd());
        }
        // 3) 文件头（页已落盘，头不会指向未初始化的页）
        for (auto& [tab_name, fh] : fhs_) {
            (void)tab_name;
            fh->flush_file_hdr();
        }
        for (auto& [ix_name, ih] : ihs_) {
            (void)ix_name;
            ih->flush_file_hdr();
        }
        // 4) 元数据
        flush_meta();
    }

    // 判定指定路径是否是一个文件夹（数据库与文件夹同名）
    bool is_dir(const std::string& db_name);

    // 创建数据库：建同名文件夹 + 空元数据文件 + 日志文件 + 干净关闭标记
    void create_db(const std::string& db_name);

    // 删除数据库：整目录递归删除（含数据/索引/meta 文件）
    void drop_db(const std::string& db_name);

    // 打开数据库：加载元数据，打开全部表数据文件与索引文件，检测崩溃并恢复/重建索引
    void open_db(const std::string& db_name);

    // 关闭数据库：脏页/文件头/元数据落盘，截断日志，写干净关闭标记
    void close_db();

    // 把数据库元数据（DbMeta）序列化写入 meta 文件
    void flush_meta();

    // 显示所有表（Wire 路径以 META→ROW*→RESULT_END 返回，文本路径走 RecordPrinter）
    void show_tables(Context* context);

    // 显示表结构（Field/Type/Index 三列表格）
    void desc_table(const std::string& tab_name, Context* context);

    // 建表：构造列元数据（连续偏移）→ 创建记录文件 → 登记元数据并持久化
    void create_table(const std::string& tab_name, const std::vector<ColDef>& col_defs, Context* context);

    // 删表：先删全部索引（关句柄+删文件），再关数据文件句柄并删文件，最后移除元数据
    void drop_table(const std::string& tab_name, Context* context);

    // 建索引：查重/清残留 → 建索引文件 → 全表扫描逐行插 B+ 树（唯一性校验）→ 更新元数据
    void create_index(const std::string& tab_name, const std::vector<std::string>& col_names, Context* context);

    // 删索引（按列名集合）：关句柄 → 删索引文件 → 从表元数据移除
    void drop_index(const std::string& tab_name, const std::vector<std::string>& col_names, Context* context);
    
    // 删索引（按列元数据集合）：转换为列名集合后委托上一重载
    void drop_index(const std::string& tab_name, const std::vector<ColMeta>& col_names, Context* context);
    
    // 显示表上全部索引（输出到 output.txt 与客户端缓冲）
    void show_index(const std::string& tab_name, Context* context);

    // 崩溃恢复专用：从数据页全量重建所有索引。
    // 进程被强制终止（SIGKILL 等）后，磁盘上的旧索引树可能处于半落盘状态
    // （父节点已刷盘、子节点未落盘），直接打开会导致恢复后的索引扫描缺行。
    // 因此崩溃后先销毁所有索引、再从数据页逐条重建，保证索引与数据一致。
    // 前提：调用时 fhs_ 中所有表的数据文件已打开。
    void rebuild_indexes_after_crash();
};