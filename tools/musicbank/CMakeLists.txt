# Runs on the PC, apart from the game: turns mainmusic.mo3 into the consoles' banks.
cmake_minimum_required(VERSION 3.13)
project(musicbank CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
	set(CMAKE_BUILD_TYPE Release)
endif()
set(MODULE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../SexyAppFramework/sound/module)
add_executable(musicbank
	MusicBank.cpp
	Mo3File.cpp
	${MODULE_DIR}/ModuleBank.cpp
	${MODULE_DIR}/ModulePlayer.cpp
)
target_compile_features(musicbank PRIVATE cxx_std_17)
target_compile_definitions(musicbank PRIVATE MODULE_PLAYER_STATS _CRT_SECURE_NO_WARNINGS NOMINMAX)
