# test 模块 README（测试数据 / 性能测试）—— 傻瓜式详解版

> 本目录存放 RMDB 的测试相关文件与**性能测试数据（TPC-C 风格）**。
> 决赛性能测试 SQL 会基于 `table_data` 里的数据加载与查询。**比赛前建议先把这些 CSV 研究透。**

---

## 一、目录结构

```
test/
├── CMakeLists.txt                      # 空构建脚本（当前无单测源码）
└── performance_test/
    └── table_data/                     # 性能测试 CSV 数据（9 个 TPC-C 表）
        ├── warehouse.csv               # 仓库表
        ├── district.csv                # 地区表
        ├── customer.csv                # 客户表
        ├── item.csv                    # 商品表
        ├── orders.csv                  # 订单表
        ├── new_orders.csv              # 新订单表
        ├── order_line.csv              # 订单明细表
        ├── stock.csv                   # 库存表
        └── history.csv                 # 历史表
```

---

## 二、各 CSV 表结构（首行是表头 = 建表依据）

| 文件 | 表头（列） | 说明 |
| --- | --- | --- |
| `warehouse.csv` | w_id, w_name, w_street_1, w_street_2, w_city, w_state, w_zip, w_tax, w_ytd | 仓库（1 个仓库 = 1 行） |
| `district.csv` | d_id, d_w_id, d_name, d_street_1, d_street_2, d_city, d_state, d_zip, d_tax, d_ytd, d_next_o_id | 地区（每仓库 10 个） |
| `customer.csv` | c_id, c_d_id, c_w_id, c_first, c_middle, c_last, c_street_1, c_street_2, c_city, c_state, c_zip, c_phone, c_since, c_credit, c_credit_lim, c_discount, c_balance, c_ytd_payment, c_payment_cnt, c_delivery_cnt, c_data | 客户 |
| `item.csv` | i_id, i_im_id, i_name, i_price, i_data | 商品 |
| `orders.csv` | o_id, o_d_id, o_w_id, o_c_id, o_entry_d, o_carrier_id, o_ol_cnt, o_all_local | 订单 |
| `new_orders.csv` | no_o_id, no_d_id, no_w_id | 新订单 |
| `order_line.csv` | ol_o_id, ol_d_id, ol_w_id, ol_number, ol_i_id, ol_supply_w_id, ol_delivery_d, ol_quantity, ol_amount, ol_dist_info | 订单明细 |
| `stock.csv` | s_i_id, s_w_id, s_quantity, s_dist_01..s_dist_10, s_ytd, s_order_cnt, s_remote_cnt, s_data | 库存 |
| `history.csv` | h_c_id, h_c_d_id, h_c_w_id, h_d_id, h_w_id, h_date, h_amount, h_data | 历史 |

---

## 三、使用方式（比赛装载流程）

1. **建表**：按表头写 `CREATE TABLE`（列类型与长度要对，注意 CHAR 长度 ≥ 数据最大长度，整行 ≤ `RM_MAX_RECORD_SIZE`=512）。
2. **装载**：`LOAD '路径/xxx.csv' INTO 表`（由 `execution/execution_manager.cpp` 的 `run_load` 实现，第一行表头自动跳过）。
3. **建议装载顺序**（外键依赖）：
   ```
   warehouse → district → customer → item → orders → new_orders → order_line → stock → history
   ```
4. **建索引**：按题目要求在常用查询列上 `CREATE INDEX`（例如 orders 的 (o_w_id,o_d_id,o_id)、order_line 的 (ol_w_id,ol_d_id,ol_o_id) 等，具体看题目 SQL）。
5. 然后跑决赛性能测试 SQL（详见项目根目录《决赛性能测试SQL示例.pdf》）。

---

## 四、参数设置 / 可调点

| 参数 | 位置 | 说明 |
| --- | --- | --- |
| 装载速度 | `common/config.h`（BUFFER_POOL_SIZE）+ 日志组提交 | 调大缓冲池、保持组提交，可显著提速 |
| CSV 路径 | LOAD 语句参数 | 用绝对路径或相对服务器 cwd 的路径 |

---

## 五、常见问题排查

| 现象 | 排查路径 |
| --- | --- |
| LOAD 报 String is too long | 建表 CHAR 长度小于数据长度；查表头对应列的实际最大长度 |
| LOAD 报 Duplicate key | 数据本身有重复主键，或建了不唯一的唯一索引（检查建表/建索引定义） |
| 装载慢 | 调大 `BUFFER_POOL_SIZE`；确认没把日志刷盘改回逐条 |
| CSV 字段带逗号/引号 | 当前 `run_load` 按逗号简单 split，含逗号的字段会错位；比赛数据一般不会这样 |
