cmake_minimum_required(VERSION 3.8)
project(aws_s3_uploader)

if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# find dependencies
find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(rosbag2_interfaces REQUIRED)
find_package(modaq_messages REQUIRED)
find_package(AWSSDK REQUIRED COMPONENTS s3)

include_directories(
  include/aws_s3_uploader
)

add_executable(aws_s3_uploader src/aws_s3_uploader.cpp)


ament_target_dependencies(aws_s3_uploader rclcpp std_msgs modaq_messages AWSSDK rosbag2_interfaces)
install(TARGETS aws_s3_uploader
  DESTINATION lib/${PROJECT_NAME})

if(BUILD_TESTING)
  find_package(ament_lint_auto REQUIRED)
  # the following line skips the linter which checks for copyrights
  # comment the line when a copyright and license is added to all source files
  set(ament_cmake_copyright_FOUND TRUE)
  # the following line skips cpplint (only works in a git repo)
  # comment the line when this package is in a git repo and when
  # a copyright and license is added to all source files
  set(ament_cmake_cpplint_FOUND TRUE)
  ament_lint_auto_find_test_dependencies()
endif()

ament_package()