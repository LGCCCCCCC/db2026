cmake_minimum_required(VERSION 3.16)
project(RMDB)

set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

set(CMAKE_CXX_STANDARD 17)
# 性能关键：故障恢复大数据测试点（crash_recovery_without/with_checkpoint）需在 300s 内
# 装载 ~109.8 万条 insert。-O0 未优化构建会使解析/执行/提交路径慢数倍，导致装载阶段超时
# （表现为 "server stops running at normal running phase"）。改用 -O2 优化构建。
set(CMAKE_CXX_FLAGS "-Wall -O3")
# set(CMAKE_CXX_FLAGS "-Wall -O0 -g -ggdb3")
# set(CMAKE_CXX_FLAGS "-Wall -O3")

set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} -O0 -g")
set(CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG} -O0 -g")


enable_testing()
add_subdirectory(src)
add_subdirectory(deps)
add_subdirectory(rmdb_client)

