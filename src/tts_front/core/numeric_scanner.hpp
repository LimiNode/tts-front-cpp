#pragma once

#include "tts_front/core/candidate_types.hpp"
#include "tts_front/core/mapped_text.hpp"
#include "tts_front/core/utf8_document.hpp"

#include <limits>
#include <optional>
#include <utility>

namespace tts_front::detail {

NumericSurfaceIndex build_numeric_surface_index(const Utf8Document& document);

// Reads only an optional sign and contiguous digits, without walking a tail.
NumericSurface scan_numeric_prefix(const Utf8Document& document, std::size_t begin);

// Lossless byte fields for language matchers. A digit run has one possible
// suffix, so a failed match resumes at integer_end (the fractional digits may
// start their own match). Admission of a matched span remains separate.
struct NumericLiteral {
    std::size_t begin;
    std::size_t integer_end;
    std::size_t end;

    bool decimal() const {
        return end != integer_end;
    }

    std::string_view integer(std::string_view input) const {
        return input.substr(begin, integer_end - begin);
    }

    std::string_view fraction(std::string_view input) const {
        return decimal() ? input.substr(integer_end + 1, end - integer_end - 1)
                         : std::string_view{};
    }
};

std::size_t scan_digits_end(std::string_view input, std::size_t begin);
std::size_t skip_numeric_space(std::string_view input, std::size_t begin);
std::optional<NumericLiteral>
next_numeric_literal(std::string_view input, std::size_t from, std::string_view separators = {});
// A leading delimiter is consumed by these formatters but does not belong
// to the number. The returned byte range excludes it.
std::optional<NumericLiteral> next_delimited_literal(std::string_view input,
                                                     std::size_t from,
                                                     std::string_view separators,
                                                     std::string_view excluded_delimiters);
std::optional<SourceRange> next_generic_number(std::string_view input, std::size_t from);
enum class MixedSearch { Candidate, Malformed };
// In mixed text a supported core consumes a separator; malformed discovery
// also sees embedded forms. A sign can itself serve as that separator.
std::optional<NumericLiteral> next_mixed_literal(std::string_view input,
                                                 std::size_t from,
                                                 std::string_view separators,
                                                 std::string_view extra_prefixes,
                                                 MixedSearch search);
// Formatter shapes, not ownership bounds. The comma shape also accepts a
// dotted fraction. As with other literals, the caller admits the whole span.
enum class DigitGrouping { Space, Comma };
std::size_t grouped_literal_end(std::string_view input, std::size_t digits, DigitGrouping grouping);
std::optional<SourceRange>
next_grouped_literal(std::string_view input, std::size_t from, DigitGrouping grouping);
// For an already recognized magnitude, admit intervening ASCII whitespace
// and return the exclusive byte end, or zero when no percent sign follows.
std::size_t percent_end(std::string_view input, std::size_t magnitude_end);

// One immutable document and surface kind per pass. The candidate and
// language-core admission grammars must not share their final tail outcomes.
struct NumericScanCursor {
    explicit NumericScanCursor(const Utf8Document& document);
    bool has_combining(std::size_t begin, std::size_t end) const;
    void check(const Utf8Document& document) const;
    void check(const Utf8Document& document, CandidateSurfaceKind kind);

    static constexpr auto uncomputed = std::numeric_limits<std::size_t>::max();
    std::size_t invalid_begin = 0;
    std::size_t invalid_end = 0;
    // Lazy, independent tables: adjacent exponent starts need not query
    // the same suffix in succession, and the grammars stop at different points.
    std::vector<std::size_t> lexical_ends;
    std::vector<std::size_t> connector_ends;
    std::vector<std::size_t> numeric_ends;
    std::vector<std::size_t> numeric_lexical_ends;
    std::vector<std::size_t> continuations;
    std::vector<std::size_t> combining;

  private:
    const Utf8Document* source;
    std::optional<CandidateSurfaceKind> surface_kind;
};

struct AdmissionCursor : NumericScanCursor {
    using NumericScanCursor::NumericScanCursor;
    enum class Grammar { LanguageCore, Candidate };
    struct Tail {
        std::size_t end = uncomputed;
        AdmissionOutcome outcome = AdmissionOutcome::None;
    };
    bool reuse_tail(AdmissionResult& result, Grammar grammar);
    void finish_tail(std::size_t point);
    std::vector<std::pair<std::size_t, AdmissionOutcome>> path;

  private:
    std::optional<Grammar> grammar;
    std::vector<Tail> tails;
};

CandidateSurface scan_candidate_surface(const Utf8Document& document,
                                        std::size_t begin,
                                        CandidateSurfaceKind kind = CandidateSurfaceKind::Numeric,
                                        NumericScanCursor* cursor = nullptr);

std::size_t scan_candidate_continuation(const Utf8Document& document,
                                        std::size_t begin,
                                        CandidateSurfaceKind kind,
                                        NumericScanCursor* cursor = nullptr);

NumericSurfaceRange scan_lexical_suffix(const Utf8Document& document,
                                        std::size_t begin,
                                        NumericScanCursor* cursor = nullptr);

// Returns the codepoint at the beginning of a currency prefix associated with
// the numeric surface at `numeric_begin`, or `numeric_begin` when none exists.
// Both sign placements (`-$1`, `$-1`) and intervening horizontal space are
// admitted. The backward scan is bounded by the immediately preceding prefix,
// so disjoint candidates remain linear over a document.
enum class CurrencyPrefixSpace { Horizontal, Group };
std::size_t
scan_currency_prefix_begin(const Utf8Document& document,
                           std::size_t numeric_begin,
                           CurrencyPrefixSpace spacing = CurrencyPrefixSpace::Horizontal);

// One document per cursor; increasing candidate queries visit each left-owner
// codepoint once and classify each owner once, including excluded numeric chains.
struct SignedColonOwnerCursor {
    std::size_t point = 0;
    std::size_t owner_begin = 0;
    std::optional<std::size_t> classified_owner;
    bool numeric_owner = false;
};

// A signed numeric/currency surface attached to a colon is unsupported. Return
// its complete prefix start, including either currency/sign order, for atomic
// admission before language or mixed-mode formatting. A preceding numeric
// component keeps ownership of its colon (clock/ratio compounds are unchanged).
std::optional<std::size_t> scan_signed_colon_prefix(const Utf8Document& document,
                                                    std::size_t numeric_begin,
                                                    SignedColonOwnerCursor* cursor = nullptr);

// Scans the numeric component of a currency surface, including an optional
// leading sign and repeated comma/dot digit groups. Validation of grouping and
// decimal precision remains language-owned; this function supplies only the
// complete neutral boundary used before typed continuation admission.
std::size_t scan_currency_numeric_end(const Utf8Document& document, std::size_t numeric_begin);

// The digit run at begin follows an immediately adjacent numeric field separator.
bool has_left_numeric_field(const Utf8Document& document, std::size_t begin);
// Recover the dotted/decimal field and its contiguous triples before a
// rejected typed suffix, even when a prior pass saw only the final run.
std::size_t attached_field_begin(const Utf8Document& document,
                                 std::size_t begin,
                                 const SourceRangeIndex* owners = nullptr);

// A whitespace-separated typed decimal or group is an independent field
// after a joined lexical decimal, not a triple belonging to that decimal.
bool starts_typed_field(const Utf8Document& document,
                        std::size_t point,
                        const SourceRangeIndex* fields);

// Skip one clause boundary or a whitespace run and test the next field.
std::size_t next_separated_field(const Utf8Document& document, std::size_t boundary);
bool independent_typed_decimal_follows(const Utf8Document& document,
                                       std::size_t boundary,
                                       const SourceRangeIndex* fields);
bool fraction_before_typed_decimal(const Utf8Document& document,
                                   const NumericSurface& numeric,
                                   const SourceRangeIndex* fields);

std::size_t numeric_sign_begin(const Utf8Document& document, std::size_t digits_begin);

// Continue a grouping head across horizontal whitespace and exact triples.
std::size_t scan_grouped_digits_end(const Utf8Document& document, const NumericSurface& numeric);
std::size_t scan_rejected_group_tail(const Utf8Document& document, std::size_t digits_end);

// A connector can introduce an entire magnitude, not merely its first digit
// run. These are neutral bounds in codepoints, never permission to read it.
// The structural scanner only needs directly attached grouped operands.
std::size_t attached_group_end(const Utf8Document& document, std::size_t boundary);
// A rejected expression already owns its first field. Every following
// operand contributes its full extent, with or without a grouped magnitude.
std::size_t rejected_operand_end(const Utf8Document& document, std::size_t boundary);
// A numeric operator immediately after a rejected typed suffix may own
// a signed/grouped operand. A later clause is not part of that operand.
std::size_t attached_multiplicative_end(const Utf8Document& document, std::size_t boundary);
NumericSurfaceRange scan_operand_suffix(const Utf8Document& document, std::size_t end);

// Ordered, disjoint grouping extents. A recognized owner ends one scan and
// starts another. An overwide head still belongs to the rejection extent;
// recording that extent does not make it valid for formatting.
std::vector<SourceRange> scan_grouped_numeric_ranges(const Utf8Document& document,
                                                     const SourceRangeIndex& barriers,
                                                     SourceRangeIndex* malformed,
                                                     const SourceRangeIndex& fields);

// Signed-colon admission can end after an overwide head or after the
// head of a dash-linked operand. Recover the uncovered triples and their
// suffix without moving the preceding owner's span.
std::optional<NumericSurfaceRange> scan_signed_colon_grouped_remainder(
    const Utf8Document& document, const CandidateSurface& candidate, std::size_t owned_end);

// Extends a numeric candidate across a connector separated from the next
// numeric token by horizontal whitespace.  This is deliberately limited to
// compound connectors; comma, dot and colon remain list/terminal boundaries.
std::size_t scan_spaced_numeric_continuation(const Utf8Document& document,
                                             std::size_t begin,
                                             CandidateSurfaceKind kind);

// Returns the complete typed admission result for a numeric surface. The
// result combines attached lexical suffixes, spaced connectors and following
// numeric tokens and records which continuation class extended the core.
AdmissionResult scan_admission(const Utf8Document& document,
                               const CandidateSurface& candidate,
                               CandidateSurfaceKind kind,
                               AdmissionCursor* cursor = nullptr);

// Returns the admission result for a language-owned typed core. The matcher
// supplies the first codepoint after the core; the shared scanner owns all
// attached/spaced continuation rules and reports the typed outcome.
AdmissionResult scan_admission(const Utf8Document& document,
                               std::size_t begin,
                               CandidateSurfaceKind kind,
                               AdmissionCursor* cursor = nullptr);

// After protection a match may include a delimiter, sign or lexical suffix.
// Check the remaining token edges without re-admitting the protected tails.
AdmissionResult scan_admission(const Utf8Document& document, SourceSpan match);

// Before protection, include any prefix belonging to this typed core and
// resolve its continuation. Offsets in the result are codepoint indices.
AdmissionResult scan_admission(const Utf8Document& document,
                               SourceSpan core,
                               CandidateSurfaceKind kind,
                               AdmissionCursor* cursor = nullptr);

std::size_t scan_protected_connector_end(const Utf8Document& document, std::size_t point);

// Neutral scan, split only where a language must classify a surface.
// Indices are codepoints in the original document, not normalized bytes.
struct NumericStructure {
    std::size_t begin = 0;
    std::size_t prefix_begin = 0;
    std::size_t currency_symbol = 0;
    bool signed_currency = false;
    bool phone = false;
    bool embedded = false;
    bool joined_lexical_decimal = false;
    bool dotted_decimal = false;
    bool dotted_suffix = false;
    std::size_t end_index = 0;
    std::size_t separators = 0;
    bool has_percent = false;
    bool percent_attached_to_numeric = false;
    bool has_range_connector = false;
    bool has_unsupported_numeric_connector = false;
    bool malformed_grouped = false;
    bool nonbreaking_grouped = false;
    bool malformed_compound = false;
    bool grouped_seen = false;
    bool grouped_operand = false;
};

std::optional<NumericStructure> scan_numeric_structure(const Utf8Document& document,
                                                       std::size_t begin,
                                                       NumericScanCursor& numeric,
                                                       AdmissionCursor& contextual,
                                                       const SourceRangeIndex* fields = nullptr);
// Resolve percent/technical tails and return the lexical suffix for classification.
SourceSpan scan_numeric_postfix(const Utf8Document& document,
                                NumericStructure& structure,
                                bool rejected_percentage);
void finish_numeric_structure(const Utf8Document& document,
                              NumericStructure& structure,
                              SourceSpan suffix,
                              bool known_stem,
                              bool valid_suffix,
                              const SourceRangeIndex* fields = nullptr);

// Returns whether `begin` is the first codepoint of a signed or unsigned
// numeric surface. Language and mixed-mode passes use this admission endpoint
// instead of reimplementing digit/sign boundary checks.
bool is_numeric_surface_start(const Utf8Document& document, std::size_t begin);
bool has_context_boundary(std::string_view input, std::size_t byte_begin);
// Language code owns suffix vocabulary, never the operand's numeric bounds.
using SurfaceClassifier =
    void (*)(std::string_view, const Utf8Document&, std::size_t, bool&, bool&);

// Both mixed recognition and decimal formatting query the same local byte interval.
class DecimalGroupIndex {
  public:
    DecimalGroupIndex() = default;
    explicit DecimalGroupIndex(const Utf8Document& input,
                               const SourceRangeIndex& fields = {},
                               const SourceRangeIndex& grouping_barriers = {},
                               SurfaceClassifier classify = nullptr);
    bool contains(std::size_t byte_offset) const;
    std::size_t continuation_end(std::size_t byte_end) const;
    std::optional<SourceRange> compound(const NumericLiteral& decimal) const;
    const std::vector<SourceRange>& connected_groups() const {
        return connected;
    }

  private:
    struct Field {
        std::size_t begin;
        std::size_t end;
        SourceRange compound;
    };
    const Field* find(std::size_t byte_offset) const;
    std::vector<Field> fields;
    std::vector<SourceRange> connected;
};

// Embedded starts belong to a word or a numeric separator. Connected
// starts may expose malformed tails but cannot own a local rewrite.
enum class NumericLeftBoundary { Independent, Connected, Embedded };
NumericLeftBoundary numeric_left_boundary(const Utf8Document& document, std::size_t begin);
// Typed rejection must precede text protection when an unclassified connector
// at the left edge can be hidden by that protection.
bool has_opaque_left_numeric_connector(const Utf8Document& document, std::size_t begin);

// Narrow cardinal+noun admission. Reject attached words, unsupported signs,
// signed-token fragments, compound connector tails (even without a following
// operand), and trailing components of space-grouped numbers.
// A horizontally spaced typographic en/em dash before a word is punctuation.
// Existing generic formatting may still handle those surfaces compatibly.
bool is_independent_cardinal_candidate(const Utf8Document& document,
                                       const CandidateSurface& candidate);

// Exact numeral origins admitted in an unshielded snapshot. A later pass may
// use the index after shielding without interpreting opaque marker bytes.
struct CardinalSourceIndex {
    std::vector<SourceRange> ranges;

    bool contains(SourceRange source) const;
};

CardinalSourceIndex build_cardinal_source_index(const MappedText& text);

std::size_t scan_numeric_continuation_points(const Utf8Document& document,
                                             std::size_t start,
                                             bool consume_lexical_suffix,
                                             NumericScanCursor* cursor = nullptr);

} // namespace tts_front::detail
