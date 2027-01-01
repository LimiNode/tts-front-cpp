#pragma once

#include "tts_front/core/source_range_index.hpp"
#include "tts_front/core/source_span.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace tts_front::detail {

struct MappedRun {
    std::size_t output_begin = 0;
    std::size_t output_end = 0;
    SourceRange source;
    bool direct_copy = false;
};

struct MappedText {
    std::string text;
    std::vector<MappedRun> runs;
    const SourceRangeIndex* preserved_ranges = nullptr;

    static MappedText from_original(std::string_view original,
                                    const SourceRangeIndex* preserved_ranges);
    std::vector<MappedRun>::const_iterator run_at(std::size_t offset) const;
    SourceRange source_range(std::size_t begin, std::size_t end) const;
    // Project fields that remain visible, allowing normalized spaces inside
    // each field but never crossing a generated reading or protection marker.
    SourceRangeIndex project_visible_ranges(const SourceRangeIndex& sources) const;
    // Both technical and structural admission see the same visible owners.
    SourceRangeIndex visible_fields(const SourceRangeIndex* fields) const;
    void append_copy(const MappedText& source, std::size_t begin, std::size_t end);
    void append_copy_with_cursor(const MappedText& source,
                                 std::size_t begin,
                                 std::size_t end,
                                 std::size_t& run_cursor);
    void append_generated(const MappedText& source,
                          std::size_t begin,
                          std::size_t end,
                          std::string_view replacement);

  private:
    void append(std::string_view value, SourceRange source, bool direct_copy);
};

} // namespace tts_front::detail
