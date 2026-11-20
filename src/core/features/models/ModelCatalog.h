#pragma once
#include <string>
#include <vector>

namespace ModelCatalog {

    struct Model {
        std::string name;
        std::string pack;
        std::string path;
        std::string preview;
        bool        ag2;
    };

    void Initialize();
    void Shutdown();

    void Refresh();
    bool Scanning();
    unsigned Revision();

    int Count();
    std::vector<Model> Snapshot();
    bool Find(const char* path, Model* out);
}