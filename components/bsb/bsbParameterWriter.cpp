#include "bsbParameterWriter.h"
#ifdef USE_BSB_PARAMETER_DUMP

  #include "bsbPacketSend.h"
  #include "bsbValueEncoder.h"

  #include "esphome/core/log.h"

namespace esphome {
  namespace bsb {

    static const char* const TAG = "bsb.set";

    BsbParameterWriter::BsbParameterWriter(
      const DumpParameter* parameters, size_t parameter_count, uint8_t device_family, uint8_t source_address, uint8_t destination_address )
        : parameters_( parameters )
        , parameter_count_( parameter_count )
        , device_family_( device_family )
        , source_address_( source_address )
        , destination_address_( destination_address ) {}

    void BsbParameterWriter::request( float number, const std::string& value ) {
      const DumpParameter* parameter = find( number );
      if( parameter == nullptr ) {
        ESP_LOGE( TAG, "Parameter %g is not a writable parameter of this controller", number );
        return;
      }
      EncodedValue encoded = encode_value( parameter->set, parameter->value, value );
      if( !encoded.error.empty() ) {
        ESP_LOGE( TAG, "Parameter %g (%s): \"%s\" rejected, %s", number, parameter->description, value.c_str(), encoded.error.c_str() );
        return;
      }
      queue_.push_back( { parameter, value, std::move( encoded.payload ) } );
    }

    const DumpParameter* BsbParameterWriter::find( float number ) const {
      for( size_t i = 0; i < parameter_count_; i++ ) {
        if( parameters_[i].number == number ) {
          return &parameters_[i];
        }
      }
      return nullptr;
    }

    optional< BsbPacket > BsbParameterWriter::poll( uint32_t now ) {
      if( queue_.empty() ) {
        return {};
      }
      if( awaiting_answer_ ) {
        if( now - sent_at_ < AnswerTimeout ) {
          return {};
        }
        if( attempts_ == Attempts ) {
          ESP_LOGE( TAG,
                    "Parameter %g: no answer to the %s",
                    current().parameter->number,
                    step_ == Step::Set ? "SET, value unknown" : "query, but the SET was acknowledged" );
          finish();
          return {};
        }
      }
      return send_current( now );
    }

    BsbPacket BsbParameterWriter::send_current( uint32_t now ) {
      attempts_++;
      awaiting_answer_ = true;
      sent_at_         = now;
      const DumpParameter& parameter = *current().parameter;
      if( step_ == Step::ReadBack ) {
        return BsbPacketGet( source_address_, destination_address_, parameter.field_id );
      }
      BsbPacketSet packet( source_address_, destination_address_, parameter.set_field_id );
      packet.payload = current().payload;
      packet.create_packet();
      return packet;
    }

    void BsbParameterWriter::handle_packet( const BsbPacket& packet ) {
      if( !awaiting_answer_ || !is_answer( packet ) ) {
        return;
      }
      if( step_ == Step::Set ) {
        handle_acknowledgement( packet );
      } else {
        handle_read_back( packet );
      }
    }

    bool BsbParameterWriter::is_answer( const BsbPacket& packet ) const {
      const DumpParameter& parameter = *current().parameter;
      const uint32_t       field_id  = step_ == Step::Set ? parameter.set_field_id : parameter.field_id;
      return packet.destinationAddress == source_address_ && packet.fieldId == field_id;
    }

    void BsbParameterWriter::handle_acknowledgement( const BsbPacket& packet ) {
      const Write& write = current();
      switch( packet.command ) {
        case BsbPacket::Command::Ack:
          step_            = Step::ReadBack;
          attempts_        = 0;
          awaiting_answer_ = false;
          return;
        case BsbPacket::Command::Nack:
          ESP_LOGE( TAG, "Parameter %g (%s): \"%s\" refused by the controller (NACK)", write.parameter->number,
                    write.parameter->description, write.value.c_str() );
          finish();
          return;
        case BsbPacket::Command::Error:
          ESP_LOGE( TAG, "Parameter %g (%s): \"%s\" answered with error %u", write.parameter->number, write.parameter->description,
                    write.value.c_str(), packet.payload.empty() ? 0u : unsigned( packet.payload[0] ) );
          finish();
          return;
        default:
          return; // not an answer to a SET
      }
    }

    void BsbParameterWriter::handle_read_back( const BsbPacket& packet ) {
      if( packet.command != BsbPacket::Command::Ret && packet.command != BsbPacket::Command::Error ) {
        return;
      }
      const Write&       write   = current();
      const DecodedValue decoded = decode_value(
        write.parameter->value, device_family_, packet.command == BsbPacket::Command::Error, packet.payload );
      if( decoded.error != DecodedValue::NoError ) {
        ESP_LOGW( TAG, "Parameter %g (%s): \"%s\" acknowledged, reading it back failed with error %u", write.parameter->number,
                  write.parameter->description, write.value.c_str(), decoded.error );
      } else if( encode_value( write.parameter->set, write.parameter->value, decoded.text ).payload != write.payload ) {
        // Compared as encoded, because "10" and "10.0" are the same temperature. The controller
        // may clamp a value to its range and still acknowledge it.
        ESP_LOGW( TAG, "Parameter %g (%s): \"%s\" acknowledged, but reads back as \"%s\"", write.parameter->number,
                  write.parameter->description, write.value.c_str(), decoded.text.c_str() );
      } else {
        ESP_LOGI( TAG, "Parameter %g (%s) set to \"%s\"", write.parameter->number, write.parameter->description, write.value.c_str() );
      }
      finish();
    }

    void BsbParameterWriter::finish() {
      queue_.pop_front();
      step_            = Step::Set;
      attempts_        = 0;
      awaiting_answer_ = false;
    }

  } // namespace bsb
} // namespace esphome

#endif
