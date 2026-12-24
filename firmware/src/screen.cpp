#include "screen.hpp"

namespace krumpli {

void Screen::number(std::uint16_t id, std::uint32_t value) {
    const auto it = sent_numbers_.find(id);
    if ((it != sent_numbers_.end() && it->second == value) || budget_ <= 0) return;
    --budget_;
    if (vt_->send_change_numeric_value(id, value)) sent_numbers_[id] = value;
}

void Screen::text(std::uint16_t id, std::size_t length, const std::string &latin2) {
    std::string s(latin2);
    s.resize(length, ' ');
    const auto it = sent_texts_.find(id);
    if ((it != sent_texts_.end() && it->second == s) || budget_ <= 0) return;
    --budget_;
    if (vt_->send_change_string_value(id, s)) sent_texts_[id] = s;
}

void Screen::fill(std::uint16_t id, std::uint8_t attribute, std::uint16_t fill_id) {
    const auto it = sent_numbers_.find(id);
    if ((it != sent_numbers_.end() && it->second == fill_id) || budget_ <= 0) return;
    --budget_;
    if (vt_->send_change_attribute(id, attribute, static_cast<std::uint32_t>(fill_id))) sent_numbers_[id] = fill_id;
}

} // namespace krumpli
