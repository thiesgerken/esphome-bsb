#include "bsb.h"
#include "bsbNumber.h"
#include "bsbPacket.h"
#include "bsbPacketReceive.h"
#include "bsbPacketSend.h"
#include "bsbSelect.h"
#include "bsbSensor.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include <cstdio>
#include <cstring>

namespace esphome {
  namespace bsb {

    const char* const TAG = "bsb.component";

    BsbComponent::BsbComponent() {}

    void BsbComponent::setup() { ESP_LOGCONFIG( TAG, "Setting up BSB component..." ); }

    void BsbComponent::dump_config() {
      ESP_LOGCONFIG( TAG, "BSB:" );
      ESP_LOGCONFIG( TAG, "  query interval: %.3fs", this->query_interval_ / 1000.0f );
      ESP_LOGCONFIG( TAG, "  retry interval: %.3fs", this->retry_interval_ / 1000.0f );
      ESP_LOGCONFIG( TAG, "  source address: 0x%02X", this->source_address_ );
      ESP_LOGCONFIG( TAG, "  destination address: 0x%02X", this->destination_address_ );
#ifdef USE_BSB_PARAMETER_DUMP
      if( parameter_dump_ != nullptr ) {
        ESP_LOGCONFIG( TAG, "  parameter dump: GET /JB, %u parameters", ( unsigned )parameter_dump_->parameter_count() );
      }
#endif

      ESP_LOGCONFIG( TAG, "  Sensors:" );
      for( const auto& item : sensors_ ) {
        BsbSensorBase* s = item.second;
        // ESP_LOGCONFIG( TAG, "    parameter number: %u", s->get_parameter_number() );
        switch( s->get_type() ) {
          case SensorType::Sensor:
            ESP_LOGCONFIG( TAG, "  - type: Sensor" );
            ESP_LOGCONFIG( TAG, "    factor: %.3f", ( ( BsbSensor* )s )->get_factor() );
            ESP_LOGCONFIG( TAG, "    divisor: %.3f", ( ( BsbSensor* )s )->get_divisor() );
            break;

#ifdef USE_TEXT_SENSOR
          case SensorType::TextSensor:
            ESP_LOGCONFIG( TAG, "  - type: Text Sensor" );
            break;
#endif

#ifdef USE_BINARY_SENSOR
          case SensorType::BinarySensor:
            ESP_LOGCONFIG( TAG, "  - type: Binary Sensor" );
            break;
#endif
        }
        ESP_LOGCONFIG( TAG, "    field ID: 0x%08X", s->get_field_id() );
        ESP_LOGCONFIG( TAG, "    update_interval: %.3fs", s->get_update_interval() / 1000.0f );
      }
      ESP_LOGCONFIG( TAG, "  Numbers:" );
      for( const auto& item : numbers_ ) {
        BsbNumberBase* n = item.second;
        // ESP_LOGCONFIG( TAG, "    parameter number: %u", s->get_parameter_number() );
        switch( n->get_type() ) {
          case NumberType::Number:
            ESP_LOGCONFIG( TAG, "  - type: Number" );
            ESP_LOGCONFIG( TAG, "    factor: %.3f", ( ( BsbNumber* )n )->get_factor() );
            ESP_LOGCONFIG( TAG, "    divisor: %.3f", ( ( BsbNumber* )n )->get_divisor() );
            ESP_LOGCONFIG( TAG, "    broadcast: %s", YESNO( ( ( BsbNumber* )n )->get_broadcast() ) );
            break;

#ifdef USE_SWITCH
          case NumberType::Switch:
            ESP_LOGCONFIG( TAG, "  - type: Switch" );
            ESP_LOGCONFIG( TAG, "    on_value: %02X", ( ( BsbSwitch* )n )->get_on_value() );
            ESP_LOGCONFIG( TAG, "    off_value: %02X", ( ( BsbSwitch* )n )->get_off_value() );
            break;
#endif
        }
        ESP_LOGCONFIG( TAG, "    field ID: 0x%08X", n->get_field_id() );
        ESP_LOGCONFIG( TAG, "    update_interval: %.3fs", n->get_update_interval() / 1000.0f );
      }
      ESP_LOGCONFIG( TAG, "  Selects:" );
      for( const auto& item : selects_ ) {
        BsbSelect* s = item.second;
        ESP_LOGCONFIG( TAG, "  - type: Select" );
        ESP_LOGCONFIG( TAG, "    field ID: 0x%08X", s->get_field_id() );
        ESP_LOGCONFIG( TAG, "    update_interval: %.3fs", s->get_update_interval() / 1000.0f );
      }
    }

    void BsbComponent::loop() {
      const uint32_t now = millis();

      while( this->available() ) {
        bsbPacketReceive.loop( this->read() ^ 0xff );
      }

      if( now > last_query_ ) {
        last_query_ = now + query_interval_;

#ifdef USE_BSB_PARAMETER_DUMP
        if( parameter_writer_ != nullptr && parameter_writer_->is_busy() ) {
          const auto packet = parameter_writer_->poll( now );
          if( packet.has_value() ) {
            write_packet( *packet );
          }
          return; // writes go first, a running dump and regular polling wait for them
        }
        if( parameter_dump_ != nullptr ) {
          const auto query = parameter_dump_->poll( now );
          if( query.has_value() ) {
            write_packet( *query );
          }
          if( parameter_dump_->is_running() ) {
            return; // regular polling pauses while a dump runs
          }
        }
#endif

        query_next_entity( now );
      }
    }

#ifdef USE_BSB_PARAMETER_DUMP
    void BsbComponent::set_parameter( float number, const std::string& value ) {
      if( parameter_writer_ == nullptr ) {
        ESP_LOGE( TAG, "set_parameter needs parameter_dump in the configuration of this bus" );
        return;
      }
      parameter_writer_->request( number, value );
    }
#endif

    void BsbComponent::query_next_entity( const uint32_t now ) {
      bool packetSent = false;

      for( auto& number : numbers_ ) {
        if( number.second->is_ready_to_set( now ) ) {
          write_packet( number.second->createPackageSet( source_address_, destination_address_ ) );

          if( number.second->get_broadcast() ) {
            number.second->reset_dirty();
            number.second->publish();
          } else {
            number.second->schedule_next_update( now, IntervalGetAfterSet );
          }

          packetSent = true;
          break;
        }
        if( number.second->is_ready_to_update( now ) ) {
          if( !number.second->get_broadcast() ) {
            write_packet( number.second->createPackageGet( source_address_, destination_address_ ) );

            packetSent = true;
            break;
          }
        }
      }

      if( !packetSent ) {
        for( auto& select : selects_ ) {
          if( select.second->is_ready_to_set( now ) ) {
            write_packet( select.second->createPackageSet( source_address_, destination_address_ ) );
            select.second->schedule_next_update( now, IntervalGetAfterSet );
            packetSent = true;
            break;
          }
          if( select.second->is_ready_to_update( now ) ) {
            write_packet( select.second->createPackageGet( source_address_, destination_address_ ) );
            packetSent = true;
            break;
          }
        }
      }

      if( !packetSent ) {
        for( auto& sensor : sensors_ ) {
          if( sensor.second->is_ready( now ) ) {
            write_packet( sensor.second->createPackageGet( source_address_, destination_address_ ) );

            break;
          }
        }
      }
    }

    void BsbComponent::callback_packet( const BsbPacket* packet ) {
      ESP_LOGD( TAG, "<<< %s", ( packet->print_packet() ).c_str() );

#ifdef USE_BSB_PARAMETER_DUMP
      if( parameter_dump_ != nullptr ) {
        parameter_dump_->handle_packet( *packet );
      }
      if( parameter_writer_ != nullptr ) {
        parameter_writer_->handle_packet( *packet );
      }
#endif

      if( packet->command == BsbPacket::Command::Inf || packet->command == BsbPacket::Command::Ret ) {
        {
          auto range = sensors_.equal_range( packet->fieldId );

          for( auto sensor = range.first; sensor != range.second; ++sensor ) {
            switch( sensor->second->get_type() ) {
              case SensorType::Sensor: {
                BsbSensor* bsbSensor = ( BsbSensor* )sensor->second;
                bsbSensor->schedule_next_regular_update( millis() );
                switch( bsbSensor->get_value_type() ) {
                  case BsbSensorValueType::UInt8:
                    bsbSensor->set_value( packet->parse_as_uint8() );
                    break;
                  case BsbSensorValueType::Int8:
                    bsbSensor->set_value( packet->parse_as_int8() );
                    break;
                  case BsbSensorValueType::Int16:
                    bsbSensor->set_value( packet->parse_as_int16() );
                    break;
                  case BsbSensorValueType::Int32:
                    bsbSensor->set_value( packet->parse_as_int32() );
                    break;
                  case BsbSensorValueType::Temperature:
                    bsbSensor->set_value( packet->parse_as_temperature() );
                    break;
                }
                bsbSensor->publish();
              } break;

#ifdef USE_TEXT_SENSOR
              case SensorType::TextSensor: {
                BsbTextSensor* bsbSensor = ( BsbTextSensor* )sensor->second;
                bsbSensor->schedule_next_regular_update( millis() );
                if (bsbSensor->get_value_type() == BsbSensorValueType::DateTime) {
                  bsbSensor->set_value( packet->parse_as_datetime() );
                } else if (bsbSensor->has_enum_mapping()) {
                  // Most enums arrive as one byte, but some controllers send two
                  // (e.g. 8000 Status Heizkreis on LMS15); `type: int16` selects that.
                  bsbSensor->set_value_int( bsbSensor->get_value_type() == BsbSensorValueType::Int16
                                              ? packet->parse_as_int16()
                                              : packet->parse_as_uint8() );
                } else {
                  bsbSensor->set_value( packet->parse_as_text() );
                }
                bsbSensor->publish();
              } break;
#endif

#ifdef USE_BINARY_SENSOR
              case SensorType::BinarySensor: {
                BsbBinarySensor* bsbSensor = ( BsbBinarySensor* )sensor->second;
                bsbSensor->schedule_next_regular_update( millis() );
                // BSB on/off values are always byte-sized; use uint8_t to avoid
                // sign extension of 0xFF (which BSB-LAN documents as a valid "on" value).
                bsbSensor->set_value( packet->parse_as_uint8() );
                bsbSensor->publish();
              } break;
#endif
            }
          }
        }

        {
          auto range = numbers_.equal_range( packet->fieldId );
          for( auto number = range.first; number != range.second; ++number ) {
            BsbNumberBase* bsbNumber = number->second;
            bsbNumber->schedule_next_regular_update( millis() );
            switch( bsbNumber->get_value_type() ) {
              case BsbNumberValueType::UInt8:
                bsbNumber->set_value( packet->parse_as_uint8() );
                break;
              case BsbNumberValueType::Int8:
                bsbNumber->set_value( packet->parse_as_int8() );
                break;
              case BsbNumberValueType::Int16:
                bsbNumber->set_value( packet->parse_as_int16() );
                break;
              case BsbNumberValueType::Int32:
                bsbNumber->set_value( packet->parse_as_int32() );
                break;
              case BsbNumberValueType::Temperature:
                bsbNumber->set_value( packet->parse_as_temperature() );
                break;
              default:
                break;
            }
          }
        }

        {
          auto range = selects_.equal_range( packet->fieldId );
          for( auto select = range.first; select != range.second; ++select ) {
            BsbSelect* bsbSelect = select->second;
            bsbSelect->schedule_next_regular_update( millis() );
            bsbSelect->set_value( packet->parse_as_int8() );
            bsbSelect->publish();
          }
        }
      }

      if( packet->command == BsbPacket::Command::Ack || packet->command == BsbPacket::Command::Nack ) {
        {
          auto range = numbers_.equal_range( packet->fieldId );
          for( auto number = range.first; number != range.second; ++number ) {
            number->second->reset_dirty();
          }
        }

        {
          auto range = selects_.equal_range( packet->fieldId );
          for( auto select = range.first; select != range.second; ++select ) {
            select->second->reset_dirty();
          }
        }
      }
    }

    void BsbComponent::write_packet( const BsbPacket& packet ) {
      if( !packet.buffer.empty() ) {
        ESP_LOGD( TAG, ">>> %s", ( packet.print_packet() ).c_str() );

        auto buffer = packet.buffer;
        for( auto& b : buffer ) {
          b ^= 0xff;
        }
        write_array( buffer );
      }
    }

  } // namespace bsb
} // namespace esphome
