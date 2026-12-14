#pragma once

#include "bsbValueDecoder.h"

#include <cstdint>
#include <string>
#include <vector>

// Port of the value encoders of BSB-LAN's set() (BSB_LAN.ino): turns a value as the dump shows
// it ("21.5", "---", "06:00-22:00 ##:##-##:## ##:##-##:##") into the payload of a SET telegram.

namespace esphome {
  namespace bsb {

    // One per case of BSB-LAN's set().
    enum class SetFormat : uint8_t {
      None,            // BSB-LAN can't set it with a SET telegram
      Number,          // the shared integer case: the number times the operand, big endian
      Enum,            // like Number, and 65535 (how the dump shows a disabled enum) disables
      DWord,           // VT_DWORD*
      HourMinutes,     // VT_HOUR_MINUTES*
      String,          // VT_STRING
      SInt1000,        // VT_SINT1000
      Temperature,     // VT_TEMP*
      Year,            // VT_YEAR
      DayMonth,        // VT_DAYMONTH
      TimeOfDay,       // VT_TIME
      VacationProgram, // VT_VACATIONPROG
      DateTime,        // VT_DATETIME
      TimeProgram,     // VT_TIMEPROG
    };

    struct SetSpec {
      SetFormat format;
      uint8_t   enable_byte;    // first payload byte of a set value; one less disables it
      uint8_t   payload_length; // value bytes after the enable byte, Number and Enum only
    };

    struct EncodedValue {
      std::string            error; // empty if the value could be encoded
      std::vector< uint8_t > payload;
    };

    // `value` is the parameter's ValueSpec, for the operand and the enum values.
    EncodedValue encode_value( const SetSpec& set, const ValueSpec& value, const std::string& text );

  } // namespace bsb
} // namespace esphome
