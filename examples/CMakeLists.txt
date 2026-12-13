add_executable(cgu_demo Demo.cpp)
target_link_libraries(cgu_demo PRIVATE clickgui)
if(MSVC)
    target_compile_options(cgu_demo PRIVATE /utf-8)
elseif(MINGW)
    # 静态链接 MinGW 运行时，生成可独立分发的单文件 exe
    target_link_options(cgu_demo PRIVATE -static)
endif()
