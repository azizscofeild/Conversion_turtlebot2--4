cmake_minimum_required(VERSION 3.8)
project(simple_tb2_nav)

if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(sensor_msgs REQUIRED)
find_package(geometry_msgs REQUIRED)

add_executable(simple_tb2_nav_node src/simple_tb2_nav_node.cpp)

ament_target_dependencies(simple_tb2_nav_node
  rclcpp
  sensor_msgs
  geometry_msgs
)

install(TARGETS
  simple_tb2_nav_node
  DESTINATION lib/${PROJECT_NAME}
)

ament_package()
