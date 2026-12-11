#pragma once

#include "types.hpp"
#include <vector>
#include <queue>
#include <cmath>
#include <algorithm>
#include <limits>

namespace prowl {

// -----------------------------------------------------------------------------
// Supercover / fine-step Line-of-Sight check
// -----------------------------------------------------------------------------
inline bool hasLineOfSight(Vec2 a, Vec2 b, const NavMap& map, float clearanceRadius = 0.0f) {
    Vec2 d = b - a;
    float dist = d.length();
    if (dist < 1e-4f) return true;

    int steps = std::max(1, static_cast<int>(std::ceil(dist * 4.5f)));
    for (int i = 1; i < steps; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(steps);
        float px = a.x + d.x * t;
        float py = a.y + d.y * t;
        if (clearanceRadius > 0.0f) {
            if (!map.isPointClear(px, py, clearanceRadius)) return false;
        } else {
            int tx = static_cast<int>(std::floor(px));
            int ty = static_cast<int>(std::floor(py));
            if (!map.inBounds(tx, ty) || !map.isPassable(tx, ty)) return false;
        }
    }
    return true;
}

// -----------------------------------------------------------------------------
// Reusable A* Pathfinder with corner-cutting prevention & LOS string-pulling
// -----------------------------------------------------------------------------
class Pathfinder {
public:
    struct Options {
        bool  allowDiagonal    = true;
        bool  smoothPath       = true;
        float clearanceRadius  = 0.20f;
        int   maxExpandedNodes = 4096;
    };

    bool findPath(const NavMap& map, Vec2 startPos, Vec2 goalPos,
                  std::vector<Vec2>& outPath, const Options& opt) {
        outPath.clear();
        const int W = map.width();
        const int H = map.height();
        if (W <= 0 || H <= 0) return false;

        GridCoord start = nearestPassable(map, toGrid(startPos));
        GridCoord goal  = nearestPassable(map, toGrid(goalPos));
        if (!map.inBounds(start.x, start.y) || !map.inBounds(goal.x, goal.y)) return false;
        if (!map.isPassable(start.x, start.y) || !map.isPassable(goal.x, goal.y)) return false;

        if (start == goal) {
            outPath.push_back(goalPos);
            return true;
        }

        // Fast path: direct clear line of sight
        if (opt.smoothPath && hasLineOfSight(startPos, goalPos, map, opt.clearanceRadius)) {
            outPath.push_back(goalPos);
            return true;
        }

        const int N = W * H;
        ensureBuffers(N);
        ++searchStamp_;
        if (searchStamp_ == 0) {
            std::fill(visitedStamp_.begin(), visitedStamp_.end(), 0);
            searchStamp_ = 1;
        }

        auto idx = [W](int x, int y) { return y * W + x; };
        auto heuristic = [](int ax, int ay, int bx, int by) {
            int dx = std::abs(ax - bx);
            int dy = std::abs(ay - by);
            int mn = std::min(dx, dy);
            int mx = std::max(dx, dy);
            return static_cast<float>(mx) + 0.41421356f * static_cast<float>(mn);
        };

        struct OpenNode {
            float f;
            int   index;
            bool operator>(const OpenNode& o) const { return f > o.f; }
        };

        std::priority_queue<OpenNode, std::vector<OpenNode>, std::greater<OpenNode>> open;

        const int startIdx = idx(start.x, start.y);
        const int goalIdx  = idx(goal.x, goal.y);

        visitedStamp_[startIdx] = searchStamp_;
        gScore_[startIdx]       = 0.0f;
        parent_[startIdx]       = -1;
        closedStamp_[startIdx]  = 0;

        open.push({heuristic(start.x, start.y, goal.x, goal.y), startIdx});

        static constexpr int DIRS8[8][2] = {
            { 1, 0}, {-1, 0}, { 0, 1}, { 0,-1},
            { 1, 1}, { 1,-1}, {-1, 1}, {-1,-1}
        };
        const int dirCount = opt.allowDiagonal ? 8 : 4;

        int expanded = 0;
        int bestIdx  = startIdx;
        float bestH  = heuristic(start.x, start.y, goal.x, goal.y);
        bool found   = false;

        while (!open.empty() && expanded < opt.maxExpandedNodes) {
            int cur = open.top().index;
            open.pop();

            if (closedStamp_[cur] == searchStamp_) continue;
            closedStamp_[cur] = searchStamp_;
            ++expanded;

            if (cur == goalIdx) {
                found = true;
                break;
            }

            int cx = cur % W;
            int cy = cur / W;
            float curG = gScore_[cur];

            float hCur = heuristic(cx, cy, goal.x, goal.y);
            if (hCur < bestH) {
                bestH   = hCur;
                bestIdx = cur;
            }

            for (int d = 0; d < dirCount; ++d) {
                int nx = cx + DIRS8[d][0];
                int ny = cy + DIRS8[d][1];
                if (!map.inBounds(nx, ny) || !map.isPassable(nx, ny)) continue;

                // Prevent diagonal corner-cutting through wall corners
                bool isDiag = (d >= 4);
                if (isDiag) {
                    if (!map.isPassable(cx + DIRS8[d][0], cy) ||
                        !map.isPassable(cx, cy + DIRS8[d][1])) {
                        continue;
                    }
                }

                int nIdx = idx(nx, ny);
                if (closedStamp_[nIdx] == searchStamp_) continue;

                float stepLen = isDiag ? 1.41421356f : 1.0f;
                float tentG   = curG + stepLen * map.tileCost(nx, ny);

                if (visitedStamp_[nIdx] != searchStamp_ || tentG < gScore_[nIdx]) {
                    visitedStamp_[nIdx] = searchStamp_;
                    gScore_[nIdx]       = tentG;
                    parent_[nIdx]       = cur;
                    float f = tentG + heuristic(nx, ny, goal.x, goal.y);
                    open.push({f, nIdx});
                }
            }
        }

        int endIdx = found ? goalIdx : bestIdx;
        if (endIdx == startIdx) return false;

        rawPath_.clear();
        for (int c = endIdx; c != -1 && c != startIdx; c = parent_[c]) {
            rawPath_.push_back(tileCenter({c % W, c / W}));
        }
        std::reverse(rawPath_.begin(), rawPath_.end());

        // Replace final waypoint with exact continuous goalPos if reachable & clear
        if (found && map.isPointClear(goalPos.x, goalPos.y, opt.clearanceRadius * 0.8f)) {
            rawPath_.back() = goalPos;
        }

        if (opt.smoothPath && rawPath_.size() > 1) {
            smoothWaypoints(map, startPos, rawPath_, outPath, opt.clearanceRadius);
        } else {
            outPath = rawPath_;
        }
        return !outPath.empty();
    }

    bool findPath(const NavMap& map, Vec2 startPos, Vec2 goalPos, std::vector<Vec2>& outPath) {
        return findPath(map, startPos, goalPos, outPath, Options{});
    }

    static GridCoord nearestPassable(const NavMap& map, GridCoord c, int maxRadius = 3) {
        if (map.inBounds(c.x, c.y) && map.isPassable(c.x, c.y)) return c;
        for (int r = 1; r <= maxRadius; ++r) {
            for (int dy = -r; dy <= r; ++dy) {
                for (int dx = -r; dx <= r; ++dx) {
                    if (std::abs(dx) != r && std::abs(dy) != r) continue;
                    int nx = c.x + dx;
                    int ny = c.y + dy;
                    if (map.inBounds(nx, ny) && map.isPassable(nx, ny)) return {nx, ny};
                }
            }
        }
        return c;
    }

private:
    void ensureBuffers(int n) {
        if (static_cast<int>(visitedStamp_.size()) < n) {
            visitedStamp_.assign(n, 0);
            closedStamp_.assign(n, 0);
            gScore_.assign(n, 0.0f);
            parent_.assign(n, -1);
        }
    }

    // Greedy LOS string-pulling to remove stair-stepping
    static void smoothWaypoints(const NavMap& map, Vec2 startPos,
                                const std::vector<Vec2>& raw,
                                std::vector<Vec2>& out,
                                float clearance) {
        out.clear();
        Vec2 anchor = startPos;
        size_t i = 0;
        while (i < raw.size()) {
            size_t farthest = i;
            for (size_t j = raw.size(); j-- > i + 1; ) {
                if (hasLineOfSight(anchor, raw[j], map, clearance)) {
                    farthest = j;
                    break;
                }
            }
            out.push_back(raw[farthest]);
            anchor = raw[farthest];
            i = farthest + 1;
        }
    }

    uint32_t             searchStamp_ = 0;
    std::vector<uint32_t> visitedStamp_;
    std::vector<uint32_t> closedStamp_;
    std::vector<float>    gScore_;
    std::vector<int>      parent_;
    std::vector<Vec2>     rawPath_;
};

// -----------------------------------------------------------------------------
// Bounded Dijkstra / Flow Field (for multi-agent chase, flee, and flanking)
// -----------------------------------------------------------------------------
class FlowField {
public:
    static constexpr float INF = 1e9f;

    void build(const NavMap& map, Vec2 targetPos, float maxCost = 42.0f) {
        w_ = map.width();
        h_ = map.height();
        const int N = w_ * h_;
        dist_.assign(N, INF);
        if (N == 0) return;

        GridCoord root = Pathfinder::nearestPassable(map, toGrid(targetPos));
        if (!map.inBounds(root.x, root.y) || !map.isPassable(root.x, root.y)) return;

        struct Node {
            float d;
            int   idx;
            bool operator>(const Node& o) const { return d > o.d; }
        };
        std::priority_queue<Node, std::vector<Node>, std::greater<Node>> pq;

        int rIdx = root.y * w_ + root.x;
        dist_[rIdx] = 0.0f;
        pq.push({0.0f, rIdx});

        static constexpr int DIRS8[8][2] = {
            { 1, 0}, {-1, 0}, { 0, 1}, { 0,-1},
            { 1, 1}, { 1,-1}, {-1, 1}, {-1,-1}
        };

        while (!pq.empty()) {
            auto [cd, cur] = pq.top();
            pq.pop();
            if (cd > dist_[cur] || cd > maxCost) continue;

            int cx = cur % w_;
            int cy = cur / w_;

            for (int d = 0; d < 8; ++d) {
                int nx = cx + DIRS8[d][0];
                int ny = cy + DIRS8[d][1];
                if (!map.inBounds(nx, ny) || !map.isPassable(nx, ny)) continue;
                bool isDiag = (d >= 4);
                if (isDiag) {
                    if (!map.isPassable(cx + DIRS8[d][0], cy) ||
                        !map.isPassable(cx, cy + DIRS8[d][1])) continue;
                }
                float nd = cd + (isDiag ? 1.41421356f : 1.0f) * map.tileCost(nx, ny);
                int nIdx = ny * w_ + nx;
                if (nd < dist_[nIdx] && nd <= maxCost) {
                    dist_[nIdx] = nd;
                    pq.push({nd, nIdx});
                }
            }
        }
    }

    float distanceAt(int tx, int ty) const {
        if (tx < 0 || tx >= w_ || ty < 0 || ty >= h_) return INF;
        return dist_[ty * w_ + tx];
    }

    float distanceAt(Vec2 p) const {
        GridCoord g = toGrid(p);
        return distanceAt(g.x, g.y);
    }

    // Returns unit flow vector toward the target (or away if invert == true).
    Vec2 sampleDirection(const NavMap& map, Vec2 pos, bool invert = false) const {
        GridCoord g = toGrid(pos);
        if (!map.inBounds(g.x, g.y)) return {0.0f, 0.0f};

        float baseD = distanceAt(g.x, g.y);
        if (baseD >= INF * 0.5f) return {0.0f, 0.0f};

        static constexpr int DIRS8[8][2] = {
            { 1, 0}, {-1, 0}, { 0, 1}, { 0,-1},
            { 1, 1}, { 1,-1}, {-1, 1}, {-1,-1}
        };

        float bestScore = invert ? -1.0f : INF;
        Vec2  bestDir{0.0f, 0.0f};

        for (int d = 0; d < 8; ++d) {
            int nx = g.x + DIRS8[d][0];
            int ny = g.y + DIRS8[d][1];
            if (!map.inBounds(nx, ny) || !map.isPassable(nx, ny)) continue;
            if (d >= 4 && (!map.isPassable(g.x + DIRS8[d][0], g.y) ||
                           !map.isPassable(g.x, g.y + DIRS8[d][1]))) continue;
            float nd = distanceAt(nx, ny);
            if (nd >= INF * 0.5f) continue;

            if (!invert ? (nd < bestScore) : (nd > bestScore)) {
                bestScore = nd;
                bestDir   = tileCenter({nx, ny}) - pos;
            }
        }
        return bestDir.normalized();
    }

    // Finds a reachable flanking / cut-off tile ahead of target's velocity or
    // offset laterally from the direct agent->target line.
    Vec2 findFlankTarget(const NavMap& map, Vec2 agentPos,
                         Vec2 targetPos, Vec2 targetVel,
                         float leadDistance = 5.5f) const {
        Vec2 fwd = targetVel.lengthSq() > 0.04f
                 ? targetVel.normalized()
                 : (targetPos - agentPos).normalized();
        Vec2 side = fwd.perp();
        if ((agentPos - targetPos).dot(side) < 0.0f) side = side * -1.0f;

        Vec2 candidates[4] = {
            targetPos + fwd * leadDistance + side * 2.5f,
            targetPos + fwd * (leadDistance * 0.7f) - side * 2.5f,
            targetPos + side * 4.5f,
            targetPos + fwd * (leadDistance * 0.5f)
        };

        Vec2  best = targetPos;
        float bestScore = -1e9f;

        for (const Vec2& cand : candidates) {
            GridCoord g = Pathfinder::nearestPassable(map, toGrid(cand), 4);
            if (!map.inBounds(g.x, g.y) || !map.isPassable(g.x, g.y)) continue;
            float dToTarget = distanceAt(g.x, g.y);
            if (dToTarget >= INF * 0.5f) continue;

            Vec2 wp = tileCenter(g);
            float dToAgent = Vec2::dist(agentPos, wp);
            // Prefer reachable points close to target's future path without being behind agent
            float score = -std::fabs(dToTarget - 4.0f) * 1.4f - dToAgent * 0.25f;
            if (score > bestScore) {
                bestScore = score;
                best = wp;
            }
        }
        return best;
    }

    // Finds a walkable retreat destination around corners away from a threat.
    Vec2 findEscapeTarget(const NavMap& map, Vec2 agentPos,
                          Vec2 threatPos, float desiredDist = 9.0f) const {
        GridCoord ag = toGrid(agentPos);
        Vec2 away = (agentPos - threatPos).normalized();
        if (away.lengthSq() < 0.01f) away = {1.0f, 0.0f};

        Vec2  best = agentPos;
        float bestScore = -1e9f;
        int   searchR = static_cast<int>(std::ceil(desiredDist));

        for (int dy = -searchR; dy <= searchR; dy += 2) {
            for (int dx = -searchR; dx <= searchR; dx += 2) {
                int tx = ag.x + dx;
                int ty = ag.y + dy;
                if (!map.inBounds(tx, ty) || !map.isPassable(tx, ty)) continue;
                Vec2 p = tileCenter({tx, ty});
                float dThreat = Vec2::dist(p, threatPos);
                float dAgent  = Vec2::dist(p, agentPos);
                if (dAgent < 2.0f || dAgent > desiredDist + 3.0f) continue;

                float losBonus = hasLineOfSight(threatPos, p, map) ? 0.0f : 3.5f;
                float score = dThreat * 1.5f + losBonus - dAgent * 0.35f;
                if (score > bestScore) {
                    bestScore = score;
                    best = p;
                }
            }
        }
        return best;
    }

private:
    int                w_ = 0;
    int                h_ = 0;
    std::vector<float> dist_;
};

// -----------------------------------------------------------------------------
// Local Steering: Wall-Sliding, Agent Separation, & Stuck Detection
// -----------------------------------------------------------------------------
struct StuckTracker {
    Vec2  anchorPos   = {0.0f, 0.0f};
    float timer       = 0.0f;
    float checkWindow = 0.65f;
    float minProgress = 0.22f;
    bool  stuck       = false;
    bool  initialized = false;

    void reset(Vec2 pos) {
        anchorPos   = pos;
        timer       = 0.0f;
        stuck       = false;
        initialized = true;
    }

    bool update(Vec2 pos, float dt, bool tryingToMove) {
        if (!initialized) { reset(pos); return false; }
        if (!tryingToMove) {
            anchorPos = pos;
            timer     = 0.0f;
            stuck     = false;
            return false;
        }
        timer += dt;
        if (timer >= checkWindow) {
            float moved = Vec2::dist(pos, anchorPos);
            stuck       = (moved < minProgress);
            anchorPos   = pos;
            timer       = 0.0f;
        }
        return stuck;
    }
};

// Slides smoothly along axis-aligned & corner obstacles without snagging.
inline Vec2 moveWithSlide(const NavMap& map, Vec2 pos, Vec2 velocity, float dt, float radius) {
    Vec2 step = velocity * dt;
    if (step.lengthSq() < 1e-10f) return pos;

    // 1. Try full step
    if (map.isPointClear(pos.x + step.x, pos.y + step.y, radius)) {
        return pos + step;
    }

    // 2. Axis-separated sliding
    Vec2 out = pos;
    bool movedX = false;
    bool movedY = false;
    if (map.isPointClear(out.x + step.x, out.y, radius)) {
        out.x += step.x;
        movedX = true;
    }
    if (map.isPointClear(out.x, out.y + step.y, radius)) {
        out.y += step.y;
        movedY = true;
    }
    if (movedX || movedY) return out;

    // 3. Corner nudge: if blocked head-on near a tile edge, slide toward tile center
    GridCoord g = toGrid(pos);
    Vec2 center = tileCenter(g);
    Vec2 nudge  = (center - pos).normalized() * (step.length() * 0.75f);
    if (map.isPointClear(pos.x + nudge.x, pos.y + nudge.y, radius)) {
        return pos + nudge;
    }
    return pos;
}

// Computes soft separation vector away from neighboring agents.
inline Vec2 computeSeparation(Vec2 selfPos, AgentId selfId,
                              const std::vector<std::pair<AgentId, Vec2>>& neighbors,
                              float radius) {
    Vec2 force{0.0f, 0.0f};
    float rSq = radius * radius;
    for (const auto& [id, nPos] : neighbors) {
        if (id == selfId) continue;
        Vec2 diff = selfPos - nPos;
        float dSq = diff.lengthSq();
        if (dSq > 1e-5f && dSq < rSq) {
            float d = std::sqrt(dSq);
            float strength = (radius - d) / radius;
            force += (diff / d) * strength;
        }
    }
    return force;
}

} // namespace prowl
