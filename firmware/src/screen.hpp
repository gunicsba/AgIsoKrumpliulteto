#pragma once
// Sends values to the VT: only what changed, and only a few in each refresh, so the bus is not flooded.
#include "isobus/isobus/isobus_virtual_terminal_client.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <string>

namespace krumpli {

class Screen {
public:
    void set_vt(std::shared_ptr<isobus::VirtualTerminalClient> vt) { vt_ = std::move(vt); }
    /// The terminal has loaded the pool and shows its values: send everything again.
    void reset() {
        sent_numbers_.clear();
        sent_texts_.clear();
    }
    void begin_refresh() { budget_ = 12; }

    /// The operator typed this value in, the terminal shows it already.
    void typed_in(std::uint16_t id, std::uint32_t value) { sent_numbers_[id] = value; }
    /// Send the value again even if it did not change.
    void forget(std::uint16_t id) { sent_numbers_.erase(id); }

    void number(std::uint16_t id, std::uint32_t value);
    void text(std::uint16_t id, std::size_t length, const std::string &latin2);
    void fill(std::uint16_t id, std::uint8_t attribute, std::uint16_t fill_id);
    bool show_mask(std::uint16_t mask) { return vt_ && vt_->send_change_active_mask(0, mask); }

private:
    std::shared_ptr<isobus::VirtualTerminalClient> vt_;
    int budget_ = 0;   // commands left in this refresh
    std::map<std::uint16_t, std::uint32_t> sent_numbers_;
    std::map<std::uint16_t, std::string> sent_texts_;
};

} // namespace krumpli
