// Bloom Verb. Copyright (C) 2026 Blush Audio.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>

namespace bv
{

// M_PI isn't standard C++, and MSVC doesn't define it by default.
inline constexpr double kPi = 3.14159265358979323846;
inline constexpr float kPiF = static_cast<float> (kPi);
inline constexpr float kTwoPiF = static_cast<float> (2.0 * kPi);

/** Exact floating-point comparison, for where exactness is the point (factory settings). */
inline bool exactlyEqual (double a, double b) noexcept { return std::equal_to<double>() (a, b); }

} // namespace bv
