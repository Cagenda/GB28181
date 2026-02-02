cmake_minimum_required(VERSION 3.4.1)
project(demo)
add_definitions("-Wall -g")
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_FLAGS "-pthread")

include_directories(/home/teamhd/demo/demo-gb/install/include/eXosip2)
include_directories(/home/teamhd/demo/demo-gb/test.h)
include_directories(/home/teamhd/demo/demo-gb/MPP/mpp/include)
include_directories(/home/teamhd/demo/demo-gb/MPP/osal/inc)
include_directories(/home/teamhd/demo/demo-gb/MPP/opencv4-1/include/opencv4)
include_directories(/home/teamhd/demo/demo-gb/decode.h)
include_directories(/home/teamhd/demo/demo-gb/frameQueue.h)
include_directories(/home/teamhd/demo/demo-gb/gb28181.h)
include_directories(/home/teamhd/demo/demo-gb/others.h)
include_directories(/home/teamhd/demo/demo-gb/push.h)
link_libraries(/home/teamhd/demo/demo-gb/install/lib/libeXosip2.so)
link_libraries(/home/teamhd/libosip2-5.3.0/install/lib/libosipparser2.so)

link_libraries(/home/teamhd/demo/demo-gb/MPP/lib/libmpi_enc.so)
link_libraries(/home/teamhd/demo/demo-gb/MPP/lib/librockchip_mpp.so)
link_directories(/home/teamhd/demo/demo-gb/MPP/lib/libosal.a)
link_directories(/home/teamhd/demo/demo-gb/MPP/opencv4-1/lib)
set(LIB_OPENCV opencv_highgui opencv_imgproc opencv_core opencv_imgcodecs opencv_videoio opencv_video)
set(output /home/teamhd/demo/demo-gb/build)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${output})
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${output})     # 静态库输出路径
add_library(demo SHARED
    test.cc
    decode.cc
    gb28181.cc
    others.cc
    push.cc
)
target_link_libraries(demo  
/home/teamhd/demo/demo-mpp/mpp/lib/libmpi_enc.so
/home/teamhd/demo/demo-mpp/mpp/lib/librockchip_mpp.so
${LIB_OPENCV})