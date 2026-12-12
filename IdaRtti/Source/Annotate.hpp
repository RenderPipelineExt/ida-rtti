#pragma once

#include "Image.hpp"
#include "Model.hpp"

namespace rtti {

struct AnnotateOptions {
    bool applyTypes;
    bool applyNames;
    bool addComments;
    bool numberSlots;
    bool createFunctions;
};

ScanOutcome Annotate(const Image& image, const ScanResult& result, const AnnotateOptions& options);

}
