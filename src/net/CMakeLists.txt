set(SOURCES wire_connection.cpp)
add_library(net STATIC ${SOURCES})
target_link_libraries(net parser execution planner analyze pthread)
