cmake_minimum_required(VERSION 3.16)

set(HG_BETA_ROLE "node" CACHE STRING "Beta build role: master or node")
if(HG_BETA_ROLE STREQUAL "node")
    set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../upstream/espectre-sdk-3.1.0/src/cpp")
elseif(NOT HG_BETA_ROLE STREQUAL "master")
    message(FATAL_ERROR "HG_BETA_ROLE must be master or node")
endif()
set(PROJECT_VER "0.9.8-espnow-beta.1")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(hellzgate)
if((HG_BETA_ROLE STREQUAL "node" AND NOT CONFIG_HG_ROLE_NODE) OR
   (HG_BETA_ROLE STREQUAL "master" AND NOT CONFIG_HG_ROLE_MASTER))
    message(FATAL_ERROR "SDK configuration and HG_BETA_ROLE disagree")
endif()
