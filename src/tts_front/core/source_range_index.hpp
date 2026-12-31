#pragma once

#include "tts_front/core/source_span.hpp"

#include <cstddef>
#include <optional>
#include <set>
#include <vector>

namespace tts_front::detail {

// An insertion-friendly source-range index shared by preservation and
// diagnostic-admission paths. Ranges are ordered by source offset and length;
// overlap queries inspect only the neighboring intervals. Merge intersections
// but not touching half-open intervals: adjacent candidates have distinct owners.
class SourceRangeIndex {
  public:
    void insert(SourceRange range);
    bool overlaps(SourceRange source) const;
    std::optional<SourceRange> first_overlap(SourceRange source) const;
    void extend_overlaps(const std::vector<SourceRange>& ranges);
    void discard_overlaps(const SourceRangeIndex& owners);
    auto begin() const {
        return ranges_.begin();
    }
    auto end() const {
        return ranges_.end();
    }

  private:
    struct Compare {
        bool operator()(const SourceRange& left, const SourceRange& right) const {
            if (left.offset != right.offset)
                return left.offset < right.offset;
            return left.length < right.length;
        }
    };

    std::set<SourceRange, Compare> ranges_;
};

} // namespace tts_front::detail
