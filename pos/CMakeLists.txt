cmake_minimum_required(VERSION 3.21)

project(flower_checkout_pos VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets Network)

qt_standard_project_setup()

# Model/API layer without widgets. It is shared by the executable and the
# optional live-API test.
add_library(flower-pos-core STATIC
    src/api_client.cpp
    src/api_client.h
    src/orders_model.cpp
    src/orders_model.h
    src/order.cpp
    src/order.h
)
target_include_directories(flower-pos-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(flower-pos-core PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Network
)

qt_add_executable(flower-pos
    src/main.cpp
    src/mainwindow.cpp
    src/mainwindow.h
)
target_link_libraries(flower-pos PRIVATE
    flower-pos-core
    Qt6::Widgets
)

install(TARGETS flower-pos
    BUNDLE DESTINATION .
    RUNTIME DESTINATION bin
)

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 6.4 REQUIRED COMPONENTS Test)

    qt_add_executable(tst-orders-model
        tests/tst_orders_model.cpp
    )
    target_link_libraries(tst-orders-model PRIVATE
        flower-pos-core
        Qt6::Test
    )
    add_test(NAME pos-model-live-api COMMAND tst-orders-model)
    set_tests_properties(pos-model-live-api PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;FLOWER_API_BASE=http://127.0.0.1:8080"
        TIMEOUT 30
    )
endif()
