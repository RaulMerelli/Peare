#pragma once

#include <array>

namespace pearegui {

struct FileTypeCategory {
    const char* id;
    const char* title;
    const char* icon;
    const char* extensions;
};

extern const std::array<FileTypeCategory, 10> fileTypeCategories;

}
