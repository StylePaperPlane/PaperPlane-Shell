#pragma once

#include "client_directory.h"
#include "command_registry.h"

struct ServerState {
    ClientDirectory clients;
    CommandRegistry commands;
};
