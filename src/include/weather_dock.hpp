//weather_dock.hpp
#pragma once

class QWidget;

// Creates and registers the dock; stores pointers in ctx()
void create_weather_dock();

// Removes the dock by id and clears ctx() pointers
void destroy_weather_dock();
