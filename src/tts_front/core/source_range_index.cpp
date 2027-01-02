#include "tts_front/core.hpp"

#include <algorithm>
#include <iterator>

namespace tts_front::detail {

void SourceRangeIndex::insert(const SourceRange range) {
    if (range.length == 0)
        return;
    SourceRange merged = range;
    auto next = ranges_.lower_bound({range.offset, 0});
    if (next != ranges_.begin()) {
        const auto previous = std::prev(next);
        if (previous->offset + previous->length > merged.offset) {
            const auto end =
                std::max(merged.offset + merged.length, previous->offset + previous->length);
            merged.offset = previous->offset;
            merged.length = end - merged.offset;
            next = ranges_.erase(previous);
        }
    }
    while (next != ranges_.end() && next->offset < merged.offset + merged.length) {
        const auto end = std::max(merged.offset + merged.length, next->offset + next->length);
        merged.length = end - merged.offset;
        next = ranges_.erase(next);
    }
    ranges_.insert(next, merged);
}

void SourceRangeIndex::extend_overlaps(const std::vector<SourceRange>& ranges) {
    for (const auto& range : ranges)
        if (overlaps(range))
            insert(range);
}

void SourceRangeIndex::discard_overlaps(const SourceRangeIndex& owners) {
    for (const auto& owner : owners) {
        auto next = ranges_.lower_bound({owner.offset, 0});
        if (next != ranges_.begin()) {
            const auto previous = std::prev(next);
            if (previous->offset + previous->length > owner.offset)
                next = ranges_.erase(previous);
        }
        while (next != ranges_.end() && next->offset < owner.offset + owner.length)
            next = ranges_.erase(next);
    }
}

bool SourceRangeIndex::overlaps(const SourceRange source) const {
    return first_overlap(source).has_value();
}

std::optional<SourceRange> SourceRangeIndex::first_overlap(const SourceRange source) const {
    if (source.length == 0 || ranges_.empty())
        return std::nullopt;
    const auto intersects = [source](const SourceRange& range) {
        return source.offset < range.offset + range.length &&
               range.offset < source.offset + source.length;
    };
    auto next = ranges_.lower_bound({source.offset, 0});
    if (next != ranges_.begin() && intersects(*std::prev(next)))
        return *std::prev(next);
    if (next != ranges_.end() && intersects(*next))
        return *next;
    return std::nullopt;
}

} // namespace tts_front::detail
