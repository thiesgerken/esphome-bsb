#pragma once

#include "esphome/core/defines.h"
#ifdef USE_BSB_PARAMETER_DUMP

  #include "bsbDumpFormat.h"
  #include "bsbPacket.h"

  #include "esphome/core/optional.h"

  #include <cstddef>
  #include <cstdint>
  #include <deque>
  #include <string>
  #include <vector>

namespace esphome {
  namespace bsb {

    // Writes parameters of the dump table by number, with values as the dump shows them, like
    // BSB-LAN's `/S<parameter>=<value>`: sends the SET telegram, waits for the acknowledgement
    // and reads the parameter back. Writes queue up and go out one after another; the result
    // of each is logged. Driven by the component loop.
    class BsbParameterWriter {
    public:
      BsbParameterWriter( const DumpParameter* parameters,
                          size_t               parameter_count,
                          uint8_t              device_family,
                          uint8_t              source_address,
                          uint8_t              destination_address );

      // Queues the write. An unknown parameter or a value that doesn't encode is logged and dropped.
      void request( float number, const std::string& value );
      bool is_busy() const { return !queue_.empty(); }

      // Advances the current write and returns the telegram to send now, if any.
      optional< BsbPacket > poll( uint32_t now );
      void                  handle_packet( const BsbPacket& packet );

    private:
      struct Write {
        const DumpParameter*   parameter;
        std::string            value;
        std::vector< uint8_t > payload;
      };
      enum class Step : uint8_t { Set, ReadBack };

      const DumpParameter* find( float number ) const;
      const Write&         current() const { return queue_.front(); }
      bool                 is_answer( const BsbPacket& packet ) const;

      BsbPacket send_current( uint32_t now );
      void      handle_acknowledgement( const BsbPacket& packet );
      void      handle_read_back( const BsbPacket& packet );
      void      finish();

      // Like BSB-LAN: three seconds for an answer. Unlike BSB-LAN, three attempts for the SET too;
      // setting a value twice does no harm.
      static constexpr uint8_t  Attempts      = 3;
      static constexpr uint32_t AnswerTimeout = 3000;

      const DumpParameter* parameters_;
      const size_t         parameter_count_;
      const uint8_t        device_family_;
      const uint8_t        source_address_;
      const uint8_t        destination_address_;

      // ponytail: unbounded, a full restore queues ~800 small writes, which fits easily
      std::deque< Write > queue_;
      Step                step_            = Step::Set;
      uint8_t             attempts_        = 0;
      bool                awaiting_answer_ = false;
      uint32_t            sent_at_         = 0;
    };

  } // namespace bsb
} // namespace esphome

#endif
