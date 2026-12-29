#pragma once

#include "tts_front.hpp"
#include "tts_front/core/candidate_types.hpp"
#include "tts_front/core/edit_script.hpp"
#include "tts_front/core/mapped_text.hpp"
#include "tts_front/core/source_range_index.hpp"
#include "tts_front/core/source_span.hpp"
#include "tts_front/core/utf8.hpp"

#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace tts_front::detail {

struct WarningSink {
    struct DiagnosticKey {
        WarningCode code;
        std::size_t offset;
        std::size_t length;

        bool operator==(const DiagnosticKey& other) const {
            return code == other.code && offset == other.offset && length == other.length;
        }
    };

    struct DiagnosticKeyHash {
        std::size_t operator()(const DiagnosticKey& key) const;
    };

    SourceRangeIndex preserved_ranges;

    explicit WarningSink(std::vector<TextWarning>& warning_output, SourceRangeIndex ranges = {});

    void preserve(SourceRange source);
    void add_range(WarningCode code, std::string message, std::size_t offset, std::size_t length);
    void add(WarningCode code, std::string message, SourceRange source);
    void replace_warning(WarningCode code,
                         SourceRange old_source,
                         std::string message,
                         SourceRange source);

    // Call once after normalization, before consuming the output vector.
    void compact_replacements();

  private:
    std::vector<TextWarning>& warnings;
    // A replacement invalidates every earlier occurrence of the old key.
    // Unrelated duplicates already in the supplied vector remain in order.
    std::unordered_map<DiagnosticKey, std::size_t, DiagnosticKeyHash> first_live;
    bool needs_compaction = false;
};

struct ProtectedSpan {
    std::string marker;
    std::string value;
};

// Reserve literal markers before the first edit. All subsequent shielding
// passes share a monotonic ID sequence, including nested technical spans.
class ProtectedSpans {
  public:
    std::string add(std::string_view input, std::string value);
    // A rendered number is opaque to another numeric pass but still has
    // a lexical left edge for lookahead from an independent candidate.
    SourceEdit protect_reading(const MappedText& input, SourceEdit edit);
    bool word_at(const MappedText& input, Utf8CodePoint point) const;
    const std::vector<ProtectedSpan>& entries() const {
        return spans;
    }

  private:
    std::vector<ProtectedSpan> spans;
    std::unordered_set<std::string> reserved;
    std::unordered_set<std::size_t> word_starts;
    std::size_t next = 0;
};

inline constexpr auto unsupported_numeric_message =
    "Unsupported numeric-like candidate preserved verbatim";

void add_protected_candidate(const MappedText& text,
                             const NumericCandidate& candidate,
                             WarningSink& warnings,
                             ProtectedSpans& protected_spans,
                             std::vector<SourceEdit>& edits);

bool overlaps_preserved_range(const MappedText& text, std::size_t begin, std::size_t end);

} // namespace tts_front::detail
