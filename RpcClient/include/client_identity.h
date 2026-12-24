#pragma once

#include <string>

struct ClientIdentity {
    std::string fingerprint;
    std::string hostName;
};

ClientIdentity LoadClientIdentity();
