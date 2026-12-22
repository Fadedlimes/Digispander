#pragma once

#include <string>
#include <vector>

#include "Session.h"

namespace expander {

class ProjectStore {
public:
    static std::string rootDir();
    static std::vector<std::string> list(const std::string& customDir = "");
    static bool saveFromSession(const std::string& name, const Session& s, const std::string& customDir = "");
    static bool loadIntoSession(const std::string& name, Session& s, const std::string& customDir = "");
    static bool remove(const std::string& name, const std::string& customDir = "");
    static void resetProjectInSession(Session& s);
    static bool loadProjectSession(const std::string& name, const Session& rigTemplate, Session& outSession, const std::string& customDir = "");
};

}  // namespace expander
