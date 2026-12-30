// Copyright 2026 Kyosuke Inoue
// SPDX-License-Identifier: Apache-2.0
//
// The structure follows yolo11PostProcessor of ESP-DL, MIT License,
// Copyright (c) 2021 Espressif Systems (Shanghai) Co., Ltd. See licenses/esp-dl-LICENSE.txt.
#include "libreyolo26.hpp"
#include "dl_math.hpp"
#include <algorithm>
#include <cmath>
#include <vector>

using dl::detect::result_t;

void preprocess_average(dl::image::ImagePreprocessor &pre, const dl::image::img_t &img)
{
    dl::TensorBase *input = pre.get_model_input();
    const int H = input->shape[1], W = input->shape[2];
    const auto &last = pre.get_src_img();
    // ESP-DL works out scale and borders and paints the borders. Inference reuses the memory
    // of the input, so with borders this has to happen every time.
    if (last.width != img.width || last.height != img.height || pre.get_border_left() || pre.get_border_top())
        pre.preprocess(img);
    const float sx = pre.get_resize_scale_x(true), sy = pre.get_resize_scale_y(true);
    if (sx <= 1.f || sy <= 1.f || input->dtype != dl::DATA_TYPE_INT8) {
        pre.preprocess(img);
        return;
    }
    const int left = pre.get_border_left(), top = pre.get_border_top();
    const int w = std::min<int>(W - left, lroundf(img.width / sx)), h = std::min<int>(H - top, lroundf(img.height / sy));

    std::vector<uint16_t> sum(img.width * 3), x0(w), x1(w);
    for (int x = 0; x < w; x++) {
        x0[x] = std::min<int>(x * sx + 1e-3f, img.width - 1);
        x1[x] = std::clamp<int>(ceilf((x + 1) * sx - 1e-3f), x0[x] + 1, img.width);
    }
    // Fixed-point factor per number of averaged pixels
    std::vector<uint32_t> factor((ceilf(sx) + 1) * (ceilf(sy) + 1) + 1);
    for (size_t n = 1; n < factor.size(); n++) factor[n] = ldexpf(65536.f / 255.f, -input->exponent) / n;
    for (int y = 0; y < h; y++) {
        const int y0 = std::min<int>(y * sy + 1e-3f, img.height - 1);
        const int y1 = std::clamp<int>(ceilf((y + 1) * sy - 1e-3f), y0 + 1, img.height);
        const int stride = img.width * 3, rows = y1 - y0;
        const uint8_t *r0 = (const uint8_t *)img.data + y0 * stride, *r1 = r0 + stride, *r2 = r1 + stride;
        uint16_t *acc = sum.data(), *const acc_end = acc + stride;
        if (rows == 3) // one pass for the usual cases: 640x480 to 256x192 and to 320x240
            while (acc != acc_end) *acc++ = *r0++ + *r1++ + *r2++;
        else if (rows == 2)
            while (acc != acc_end) *acc++ = *r0++ + *r1++;
        else {
            std::copy(r0, r0 + stride, acc);
            for (int r = 1; r < rows; r++)
                for (int i = 0; i < stride; i++) acc[i] += r0[r * stride + i];
        }

        int8_t *dst = (int8_t *)input->data + ((top + y) * W + left) * 3;
        for (int x = 0; x < w; x++) {
            const uint16_t *p = &sum[x0[x] * 3], *const end = &sum[0] + x1[x] * 3;
            const uint32_t k = factor[(x1[x] - x0[x]) * rows];
            uint32_t r = 0, g = 0, b = 0;
            for (; p != end; p += 3) r += p[0], g += p[1], b += p[2];
            dst[0] = std::min<uint32_t>((r * k + 32768) >> 16, 127);
            dst[1] = std::min<uint32_t>((g * k + 32768) >> 16, 127);
            dst[2] = std::min<uint32_t>((b * k + 32768) >> 16, 127);
            dst += 3;
        }
    }
}

template <typename Box, typename Score>
void LibreYOLO26PostProcessor::parse(dl::TensorBase *box, dl::TensorBase *score, int stride)
{
    const int H = score->shape[1], W = score->shape[2], C = score->shape[3];
    const Box *b = (const Box *)box->data;
    const Score *s = (const Score *)score->data;
    const float box_scale = ldexpf(1.f, box->exponent) * stride;
    const float score_scale = ldexpf(1.f, score->exponent);
    // Compare in the logit domain so that low scores never touch float math.
    const int thr = (int)floorf(dl::math::inverse_sigmoid(m_score_thr) / score_scale);
    const float inv_x = m_image_preprocessor->get_resize_scale_x(true);
    const float inv_y = m_image_preprocessor->get_resize_scale_y(true);
    const int left = m_image_preprocessor->get_border_left();
    const int top = m_image_preprocessor->get_border_top();

    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++, b += 4, s += C) {
            for (int c = 0; c < C; c++) {
                if (s[c] <= thr)
                    continue;
                const float cx = (x + 0.5f) * stride, cy = (y + 0.5f) * stride;
                m_box_list.push_back({c,
                                      dl::math::sigmoid(s[c] * score_scale),
                                      {(int)lroundf((cx - b[0] * box_scale - left) * inv_x),
                                       (int)lroundf((cy - b[1] * box_scale - top) * inv_y),
                                       (int)lroundf((cx + b[2] * box_scale - left) * inv_x),
                                       (int)lroundf((cy + b[3] * box_scale - top) * inv_y)},
                                      {}});
            }
        }
    }
}

void LibreYOLO26PostProcessor::nms_per_class()
{
    m_box_list.sort(dl::detect::greater_box);
    int kept = 0;
    for (auto a = m_box_list.begin(); a != m_box_list.end(); ++a) {
        if (++kept >= m_top_k) {
            m_box_list.erase(std::next(a), m_box_list.end());
            break;
        }
        for (auto b = std::next(a); b != m_box_list.end();) {
            const int w = std::min(a->box[2], b->box[2]) - std::max(a->box[0], b->box[0]);
            const int h = std::min(a->box[3], b->box[3]) - std::max(a->box[1], b->box[1]);
            const float inter = (w > 0 && h > 0) ? (float)w * h : 0.f;
            const bool drop = a->category == b->category &&
                inter > m_nms_thr * (a->box_area() + b->box_area() - inter);
            b = drop ? m_box_list.erase(b) : std::next(b);
        }
    }
}

void LibreYOLO26PostProcessor::postprocess()
{
    static const char *boxes[] = {"box0", "box1", "box2"}, *scores[] = {"score0", "score1", "score2"};
    for (int i = 0; i < 3; i++) {
        dl::TensorBase *b = m_model->get_output(boxes[i]), *s = m_model->get_output(scores[i]);
        const bool b16 = b->dtype == dl::DATA_TYPE_INT16, s16 = s->dtype == dl::DATA_TYPE_INT16;
        const int stride = 8 << i;
        if (b16 && s16)
            parse<int16_t, int16_t>(b, s, stride);
        else if (b16)
            parse<int16_t, int8_t>(b, s, stride);
        else if (s16)
            parse<int8_t, int16_t>(b, s, stride);
        else
            parse<int8_t, int8_t>(b, s, stride);
    }
    nms_per_class();
}
