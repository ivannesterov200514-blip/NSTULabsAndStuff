#pragma once
#include "codec.h"

bool sendRequest(int client_sc, const Frame& request, Frame& response);
