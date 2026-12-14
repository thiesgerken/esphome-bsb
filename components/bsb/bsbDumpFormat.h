#pragma once

#include "bsbValueDecoder.h"
#include "bsbValueEncoder.h"

#include <cstdint>
#include <string>

// The output format of BSB-LAN's JSON backup (`/JB`), which BSB-LAN's `/JS` can restore.

namespace esphome {
  namespace bsb {

    // One writable parameter, generated from BSB-LAN's controller specific definitions: the
    // dump reads it, set_parameter writes it.
    struct DumpParameter {
      float       number;   // BSB-LAN's parameter number ("ProgNr"), may have one decimal (701.1)
      uint32_t    field_id; // as queried and as expected in the answer
      ValueSpec   value;
      uint32_t    set_field_id; // as set and as expected in the acknowledgement
      SetSpec     set;
      const char* category;
      const char* description;
    };

    // The dump is one JSON object, one parameter per line: header, lines joined by the
    // separator, footer.
    constexpr const char* DumpHeader        = "{\r\n";
    constexpr const char* DumpLineSeparator = ",\r\n";
    constexpr const char* DumpFooter        = "\r\n}\r\n";

    std::string format_dump_line( const DumpParameter& parameter, const std::string& value, uint8_t destination_address );

  } // namespace bsb
} // namespace esphome
