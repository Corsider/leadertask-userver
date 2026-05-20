cmake_minimum_required(VERSION 3.12...3.31)
project(jwt_auth CXX)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(DownloadUserver)

find_package(
    userver
    COMPONENTS core postgresql mongo chaotic#
    QUIET
)
if(NOT userver_FOUND)
    # Tries TRY_DIR first, falls back to downloading userver from GitHub using CPM.
    download_userver(TRY_DIR third_party/userver)
endif()

#finding jwt-cpp
# find_package(jwt-cpp QUIET)
# if (NOT jwt-cpp_FOUND)
#   message("Loading JWT-CPP")
#   include(cmake/get_cpm.cmake)
#   # download jwt-cpp
#   CPMAddPackage(
#     NAME jwt-cpp
#     GIT_REPOSITORY https://github.com/Thalhammer/jwt-cpp.git
#     GIT_TAG 0.7.2
#     OPTIONS "JWT_BUILD_EXAMPLES OFF" "JWT_BUILD_TESTS OFF" "JWT_CMAKE_FILES_INSTALL ON"
#     )
# endif()
add_subdirectory(third_party/jwt-cpp)
#target_link_libraries(${PROJECT_NAME}_objs PUBLIC jwt-cpp)


find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(RABBITMQ librabbitmq)
endif()

if(NOT RABBITMQ_FOUND)
    find_path(RABBITMQ_INCLUDE_DIR amqp.h PATHS /usr/include)
    find_library(RABBITMQ_LIB rabbitmq PATHS /usr/lib /usr/lib/x86_64-linux-gnu)
    if(RABBITMQ_INCLUDE_DIR AND RABBITMQ_LIB)
        set(RABBITMQ_FOUND TRUE)
        set(RABBITMQ_INCLUDE_DIRS ${RABBITMQ_INCLUDE_DIR})
        set(RABBITMQ_LIBRARIES ${RABBITMQ_LIB})
    endif()
endif()

if(NOT RABBITMQ_FOUND)
    message(FATAL_ERROR "err")
endif()

userver_setup_environment()

# Common sources
include_directories(src)

add_library(
    ${PROJECT_NAME}_objs OBJECT
    src/greeting.cpp #
    src/auth/jwt_auth_checker.cpp #
    src/auth/jwt_auth_factory.cpp #
    src/users_storage.hpp
    src/views/users/login.cpp
    src/views/users/signup.cpp
    src/views/users/search.cpp
    src/views/goals/create.cpp
    src/views/goals/list.cpp
    src/views/tasks/create.cpp
    src/views/tasks/update.cpp
    src/views/tasks/list.cpp
    src/views/hello/handler.cpp #
    src/repositories/goals_repository.cpp
    src/repositories/tasks_repository.cpp
    src/repositories/users_repository.cpp
    src/events/event_publisher.cpp
)
target_link_libraries(
    ${PROJECT_NAME}_objs
    PUBLIC userver::core #
    PUBLIC userver::postgresql
    PUBLIC userver::mongo
    #PUBLIC jwt-cpp::jwt-cpp #
    PUBLIC jwt-cpp
    PUBLIC ${RABBITMQ_LIBRARIES}
    PUBLIC uuid
)
target_include_directories(${PROJECT_NAME}_objs PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/ ${RABBITMQ_INCLUDE_DIRS})

# /// [chaotic] cmake
file(GLOB_RECURSE SCHEMAS ${CMAKE_CURRENT_SOURCE_DIR}/docs/*.yaml)
userver_target_generate_chaotic(
    ${PROJECT_NAME}-chgen
    # Generate serializers for responses
    GENERATE_SERIALIZERS
    # Map '/components/schemas/*' JSONSchema types to C++ types in 'jwt-auth::STEM' namespace
    LAYOUT "/components/schemas/([^/]*)/=jwt_auth::{stem}::{0}"
    OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/src
    SCHEMAS ${SCHEMAS}
    RELATIVE_TO ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(${PROJECT_NAME}_objs PUBLIC ${PROJECT_NAME}-chgen)
# /// [chaotic]


# The Service
add_executable(${PROJECT_NAME} src/main.cpp)
target_link_libraries(${PROJECT_NAME} PRIVATE ${PROJECT_NAME}_objs)

# Event Consumer
add_executable(event_consumer src/event_consumer.cpp)
target_link_libraries(event_consumer PRIVATE ${RABBITMQ_LIBRARIES} uuid)
target_include_directories(event_consumer PUBLIC ${RABBITMQ_INCLUDE_DIRS})

# Functional testing
userver_testsuite_add_simple(REQUIREMENTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/requirements.txt)

# Install
include(GNUInstallDirs)

if(DEFINED ENV{PREFIX})
    message(STATUS "Set install prefix: $ENV{PREFIX}")
    file(TO_CMAKE_PATH "$ENV{PREFIX}" PREFIX_PATH)
    set(CMAKE_INSTALL_PREFIX "${PREFIX_PATH}")
endif()

file(GLOB CONFIGS_FILES ${CMAKE_CURRENT_SOURCE_DIR}/configs/*.yaml ${CMAKE_CURRENT_SOURCE_DIR}/configs/*.json)

install(
    TARGETS ${PROJECT_NAME} event_consumer
    DESTINATION ${CMAKE_INSTALL_BINDIR}
    COMPONENT ${PROJECT_NAME}
)
install(
    FILES ${CONFIGS_FILES}
    DESTINATION ${CMAKE_INSTALL_SYSCONFDIR}/${PROJECT_NAME}
    COMPONENT ${PROJECT_NAME}
)