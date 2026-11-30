#pragma once
#include "watcher.h"

struct DisplayRoutes { std::vector<PathInfo> routes; };
Layout composeHome(const Profile& profile, const Layout& live, const std::vector<Monitor>& active,
                   const std::vector<Monitor>& names, const std::vector<DisplayRoutes>& targets);
