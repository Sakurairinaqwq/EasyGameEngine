cmake_minimum_required(VERSION 3.20)
project(EGEMath LANGUAGES CXX)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    include(CTest)
endif()

add_library(EGEMath STATIC
    src/Mathics.cpp
    src/GeometryConstants.cpp
    src/Vector2.cpp
    src/Vector3.cpp
    src/Vector4.cpp
    src/EulerAngles.cpp
    src/Quaternion.cpp
    src/Matrix2.cpp
    src/Matrix3.cpp
    src/Matrix3x4.cpp
    src/Matrix4.cpp
    src/Transform2D.cpp
    src/Transform3D.cpp
    src/Transforms3D.cpp
    src/Box.cpp
    src/ColliderBox2D.cpp
    src/Plane.cpp
    src/Ray.cpp
    src/Triangle2D.cpp
    src/Polygon2D.cpp
    src/Viewport.cpp
    src/Bounds.cpp
    src/Frustum.cpp
    src/Camera.cpp
    src/Camera2D.cpp
    src/Color.cpp
    src/Intersection.cpp
    src/Random.cpp
    src/Ratio.cpp
)
target_include_directories(EGEMath PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(EGEMath PUBLIC cxx_std_20)
if(MSVC)
    target_compile_options(EGEMath PRIVATE /utf-8 /permissive- /fp:precise)
endif()

if(BUILD_TESTING)
    add_executable(EGEMathTests tests/MathTests.cpp)
    target_link_libraries(EGEMathTests PRIVATE EGEMath)
    add_test(NAME EGEMathTests COMMAND EGEMathTests)
endif()
