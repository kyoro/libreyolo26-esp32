// Copyright 2026 Kyosuke Inoue
// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "dl_detect_postprocessor.hpp"

// Letterboxes an RGB888 image into the model input like ImagePreprocessor::preprocess(), but
// averages the source pixels under each output pixel. ESP-DL picks a single one, which costs
// accuracy when the image shrinks a lot. For INT8 inputs in [0, 1].
void preprocess_average(dl::image::ImagePreprocessor &pre, const dl::image::img_t &img);

// LibreYOLO26 head: per scale one box map (l, t, r, b in cells, may be negative)
// and one class-logit map, both NHWC. Needs NMS, unlike Ultralytics' YOLO26.
class LibreYOLO26PostProcessor : public dl::detect::DetectPostprocessor {
    template <typename Box, typename Score>
    void parse(dl::TensorBase *box, dl::TensorBase *score, int stride);
    void nms_per_class();

public:
    using DetectPostprocessor::DetectPostprocessor;
    void postprocess() override;
};
