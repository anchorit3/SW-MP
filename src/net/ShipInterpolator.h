#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace swmp {

constexpr float kInterpTeleportDistSq = 150.0f * 150.0f;
constexpr float kInterpMaxSpeed       = 250.0f;
constexpr float kInterpMaxLeadSec     = 0.12f;
constexpr float kInterpMinSnapDtSec   = 0.015f;
constexpr float kInterpMaxSnapDtSec   = 0.50f;

inline bool IsNewerSnapshotSeq(uint32_t incomingSeq, uint32_t lastSeq, bool hasLastSeq) {
    if (!hasLastSeq) {
        return true;
    }
    return static_cast<int32_t>(incomingSeq - lastSeq) > 0;
}

inline bool IsAcceptedSnapshotSeq(uint32_t incomingSeq, uint32_t lastSeq, bool hasLastSeq) {
    if (!hasLastSeq) {
        return true;
    }
    return static_cast<int32_t>(incomingSeq - lastSeq) >= 0;
}

struct ShipMotionState {
    float    pos[3]      = { 0.0f, 0.0f, 0.0f };
    float    quat[4]     = { 0.0f, 0.0f, 0.0f, 1.0f };
    float    vel[3]      = { 0.0f, 0.0f, 0.0f };
    uint64_t lastRecvMs  = 0;
    bool     hasTarget   = false;
    bool     snappedOnce = false;
};

inline void NormalizeQuat(float q[4]) {
    if (!std::isfinite(q[0]) || !std::isfinite(q[1]) ||
        !std::isfinite(q[2]) || !std::isfinite(q[3])) {
        q[0] = 0.0f; q[1] = 0.0f; q[2] = 0.0f; q[3] = 1.0f;
        return;
    }
    const float lenSq = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
    if (lenSq <= 1e-8f) {
        q[0] = 0.0f; q[1] = 0.0f; q[2] = 0.0f; q[3] = 1.0f;
        return;
    }
    const float invLen = 1.0f / std::sqrt(lenSq);
    for (int k = 0; k < 4; ++k) {
        q[k] *= invLen;
    }
}

inline void SlerpQuat(const float a[4], const float b[4], float t, float out[4]) {
    const float tc = std::clamp(t, 0.0f, 1.0f);
    float bSigned[4] = { b[0], b[1], b[2], b[3] };
    float dot = a[0] * bSigned[0] + a[1] * bSigned[1] + a[2] * bSigned[2] + a[3] * bSigned[3];
    if (dot < 0.0f) {
        dot = -dot;
        for (int k = 0; k < 4; ++k) {
            bSigned[k] = -bSigned[k];
        }
    }
    if (dot > 0.9995f) {
        for (int k = 0; k < 4; ++k) {
            out[k] = a[k] + (bSigned[k] - a[k]) * tc;
        }
        NormalizeQuat(out);
        return;
    }
    const float clampedDot = std::clamp(dot, -1.0f, 1.0f);
    const float theta = std::acos(clampedDot);
    const float sinTheta = std::sin(theta);
    if (sinTheta <= 1e-6f) {
        for (int k = 0; k < 4; ++k) {
            out[k] = bSigned[k];
        }
        NormalizeQuat(out);
        return;
    }
    const float w0 = std::sin((1.0f - tc) * theta) / sinTheta;
    const float w1 = std::sin(tc * theta) / sinTheta;
    for (int k = 0; k < 4; ++k) {
        out[k] = a[k] * w0 + bSigned[k] * w1;
    }
    NormalizeQuat(out);
}

inline void PushShipSnapshot(ShipMotionState& st, const float newPos[3], const float newQuat[4],
                             uint64_t nowMs, bool resetMotion) {
    for (int k = 0; k < 3; ++k) {
        if (!std::isfinite(newPos[k])) return;
    }
    for (int k = 0; k < 4; ++k) {
        if (!std::isfinite(newQuat[k])) return;
    }

    if (!resetMotion && st.hasTarget && st.lastRecvMs > 0 && nowMs > st.lastRecvMs) {
        const float dtSnap = static_cast<float>(nowMs - st.lastRecvMs) * 0.001f;
        const float dx = newPos[0] - st.pos[0];
        const float dy = newPos[1] - st.pos[1];
        const float dz = newPos[2] - st.pos[2];
        const float distSq = dx * dx + dy * dy + dz * dz;
        if (dtSnap >= kInterpMinSnapDtSec && dtSnap <= kInterpMaxSnapDtSec && distSq < kInterpTeleportDistSq) {
            float v[3] = { dx / dtSnap, dy / dtSnap, dz / dtSnap };
            const float speedSq = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
            if (speedSq > kInterpMaxSpeed * kInterpMaxSpeed) {
                const float scale = kInterpMaxSpeed / std::sqrt(speedSq);
                for (int k = 0; k < 3; ++k) {
                    v[k] *= scale;
                }
            }
            const float prevSpeedSq = st.vel[0] * st.vel[0] + st.vel[1] * st.vel[1] + st.vel[2] * st.vel[2];
            if (prevSpeedSq > 1e-6f) {
                for (int k = 0; k < 3; ++k) {
                    st.vel[k] = st.vel[k] * 0.45f + v[k] * 0.55f;
                }
            } else {
                for (int k = 0; k < 3; ++k) {
                    st.vel[k] = v[k];
                }
            }
        } else {
            st.vel[0] = st.vel[1] = st.vel[2] = 0.0f;
        }
    } else {
        st.vel[0] = st.vel[1] = st.vel[2] = 0.0f;
    }

    for (int k = 0; k < 3; ++k) {
        st.pos[k] = newPos[k];
    }
    for (int k = 0; k < 4; ++k) {
        st.quat[k] = newQuat[k];
    }
    NormalizeQuat(st.quat);
    st.lastRecvMs = nowMs;
    st.hasTarget = true;
    if (resetMotion) {
        st.snappedOnce = false;
    }
}

inline void SampleShipTransform(const ShipMotionState& st, const float curPos[3], const float curQuat[4],
                                float dt, uint64_t nowMs, bool paused,
                                float outPos[3], float outQuat[4]) {
    if (!st.snappedOnce) {
        for (int k = 0; k < 3; ++k) outPos[k] = st.pos[k];
        for (int k = 0; k < 4; ++k) outQuat[k] = st.quat[k];
        return;
    }
    const float ageSec = (paused || st.lastRecvMs == 0 || nowMs <= st.lastRecvMs)
        ? 0.0f
        : std::clamp(static_cast<float>(nowMs - st.lastRecvMs) * 0.001f, 0.0f, kInterpMaxLeadSec);
    float predPos[3] = {};
    for (int k = 0; k < 3; ++k) {
        predPos[k] = st.pos[k] + st.vel[k] * ageSec;
    }
    const float dx = predPos[0] - curPos[0];
    const float dy = predPos[1] - curPos[1];
    const float dz = predPos[2] - curPos[2];
    if (dx * dx + dy * dy + dz * dz >= kInterpTeleportDistSq) {
        for (int k = 0; k < 3; ++k) outPos[k] = st.pos[k];
        for (int k = 0; k < 4; ++k) outQuat[k] = st.quat[k];
        return;
    }
    const float posAlpha = std::clamp(1.0f - std::exp(-dt * 18.0f), 0.05f, 1.0f);
    const float rotAlpha = std::clamp(1.0f - std::exp(-dt * 20.0f), 0.05f, 1.0f);
    for (int k = 0; k < 3; ++k) {
        outPos[k] = curPos[k] + (predPos[k] - curPos[k]) * posAlpha;
    }
    SlerpQuat(curQuat, st.quat, rotAlpha, outQuat);
}

} // namespace swmp
