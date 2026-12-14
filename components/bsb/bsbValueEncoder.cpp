#include "bsbValueEncoder.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace esphome {
  namespace bsb {

    namespace {

      using Payload = std::vector< uint8_t >;

      constexpr const char* Disabled = "---"; // BSB-LAN's STR_DISABLED
      // BSB-LAN's MAX_PARAM_LEN, including the terminating NUL of a string
      constexpr size_t MaxPayloadLength = 22;

      EncodedValue encoded( Payload payload ) { return { "", std::move( payload ) }; }

      EncodedValue invalid( const std::string& error ) { return { error, {} }; }

      bool is_disabled( const std::string& text ) { return text == Disabled; }

      // BSB-LAN reads numbers with atoi()/atof() and takes garbage as 0. We refuse it instead:
      // an optional minus, digits, and an optional fraction.
      bool is_decimal( const std::string& text ) {
        size_t i = text[0] == '-' ? 1 : 0;
        size_t digits = 0;
        for( ; i < text.size() && isdigit( ( unsigned char )text[i] ); i++ ) {
          digits++;
        }
        if( i < text.size() && text[i] == '.' ) {
          for( i++; i < text.size() && isdigit( ( unsigned char )text[i] ); i++ ) {
            digits++;
          }
        }
        return digits > 0 && i == text.size();
      }

      uint8_t enable_byte( const SetSpec& set, bool disabled ) { return disabled ? set.enable_byte - 1 : set.enable_byte; }

      // Port of the shared integer case of set(), including its rounding of the fraction.
      EncodedValue encode_number( const SetSpec& set, const ValueSpec& value, const std::string& text ) {
        const bool disabled_enum = set.format == SetFormat::Enum && text == "65535";
        const bool disabled      = is_disabled( text ) || disabled_enum;
        // BSB-LAN sends the number it parsed along with the disabling enable byte.
        uint32_t t = disabled_enum ? 0xFFFF : 0;
        if( !disabled ) {
          if( !is_decimal( text ) ) {
            return invalid( "not a number" );
          }
          const bool  negative = text[0] == '-';
          const char* val      = text.c_str();
          t                    = atoi( negative ? val + 1 : val ) * value.operand;
          const char* fraction = strchr( val, '.' );
          if( fraction != nullptr ) {
            fraction++;
            const int length = strlen( fraction );
            uint32_t  part   = atoi( fraction ) * value.operand;
            for( int d = 0; d < length; d++ ) {
              if( part % 10 > 4 && d + 1 == length ) {
                part += 10;
              }
              part /= 10;
            }
            t += part;
          }
          if( negative ) {
            t = -1 * ( int )t;
          }

          // BSB-LAN cuts off what doesn't fit; we refuse it.
          const unsigned bits = set.payload_length * 8;
          if( bits < 32 ) {
            const int32_t signed_value = int32_t( t );
            const bool    fits = negative ? signed_value >= -( int32_t( 1 ) << ( bits - 1 ) ) : ( t >> bits ) == 0;
            if( !fits ) {
              return invalid( "out of range" );
            }
          }
          if( value.enum_values != nullptr && !value.enum_values->contains( t ) ) {
            return invalid( "not a value of the parameter's enum" );
          }
        }

        Payload payload = { enable_byte( set, disabled ) };
        for( int byte = set.payload_length - 1; byte >= 0; byte-- ) {
          payload.push_back( ( t >> ( byte * 8 ) ) & 0xFF );
        }
        return encoded( payload );
      }

      EncodedValue encode_dword( const SetSpec& set, const std::string& text ) {
        if( is_disabled( text ) ) {
          return encoded( { enable_byte( set, true ), 0, 0, 0, 0 } );
        }
        if( !is_decimal( text ) || text[0] == '-' || text.find( '.' ) != std::string::npos ) {
          return invalid( "not an unsigned integer" );
        }
        const uint32_t t = strtoul( text.c_str(), nullptr, 10 );
        return encoded( { set.enable_byte, uint8_t( t >> 24 ), uint8_t( t >> 16 ), uint8_t( t >> 8 ), uint8_t( t ) } );
      }

      // Unlike BSB-LAN, "--:--" also disables: that is how the dump shows a disabled time, and
      // BSB-LAN would set it to 00:00.
      EncodedValue encode_hour_minutes( const SetSpec& set, const std::string& text ) {
        if( is_disabled( text ) || text == "--:--" ) {
          return encoded( { enable_byte( set, true ), 0, 0 } );
        }
        unsigned hour, minute;
        char     rest;
        if( sscanf( text.c_str(), "%2u:%2u%c", &hour, &minute, &rest ) != 2 || hour > 23 || minute > 59 ) {
          return invalid( "not a time (hh:mm)" );
        }
        return encoded( { set.enable_byte, uint8_t( hour ), uint8_t( minute ) } );
      }

      EncodedValue encode_string( const std::string& text ) {
        if( text.size() >= MaxPayloadLength ) {
          return invalid( "longer than 21 characters" );
        }
        Payload payload( text.begin(), text.end() );
        payload.push_back( 0 );
        return encoded( payload );
      }

      // VT_SINT1000 and VT_TEMP: the number times the operand as a 16 bit word.
      EncodedValue encode_word( const SetSpec& set, float operand, const std::string& text ) {
        const bool disabled = is_disabled( text );
        if( !disabled && !is_decimal( text ) ) {
          return invalid( "not a number" );
        }
        const uint16_t t = ( int )( atof( text.c_str() ) * operand );
        return encoded( { enable_byte( set, disabled ), uint8_t( t >> 8 ), uint8_t( t ) } );
      }

      // BSB-LAN's dayofweek(): Zeller's congruence, 1 = Monday ... 7 = Sunday.
      int day_of_week( uint8_t day, uint8_t month, uint16_t year ) {
        if( month < 3 ) {
          month += 12;
          year--;
        }
        return ( ( ( 13 * month + 3 ) / 5 + day + year + year / 4 - year / 100 + year / 400 ) % 7 ) + 1;
      }

      EncodedValue encode_date_time( const SetSpec& set, const std::string& text ) {
        int     d = 1, m = 1, y = 0xFF, hour = 0xFF, min = 0xFF, sec = 0xFF;
        uint8_t date_flag = 0;
        const bool disabled = is_disabled( text );
        if( !disabled ) {
          const char* val = text.c_str();
          switch( set.format ) {
            case SetFormat::Year:
              if( sscanf( val, "%d", &y ) != 1 ) {
                return invalid( "not a year" );
              }
              date_flag = 0x0F;
              break;
            case SetFormat::DayMonth:
            case SetFormat::VacationProgram:
              if( sscanf( val, "%d.%d.", &d, &m ) != 2 ) {
                return invalid( "not a day and month (dd.mm.)" );
              }
              date_flag = set.format == SetFormat::DayMonth ? 0x16 : 0x17;
              break;
            case SetFormat::TimeOfDay:
              if( sscanf( val, "%d:%d:%d", &hour, &min, &sec ) != 3 ) {
                return invalid( "not a time (hh:mm:ss)" );
              }
              date_flag = 0x1D;
              break;
            default: // DateTime
              if( sscanf( val, "%d.%d.%d%*c%d:%d:%d", &d, &m, &y, &hour, &min, &sec ) != 6 ) {
                return invalid( "not a date and time (dd.mm.yyyy hh:mm:ss)" );
              }
              break;
          }
        }
        uint8_t dow = day_of_week( d, m, y );
        if( set.format == SetFormat::VacationProgram ) {
          y         = 1900;
          dow       = 0;
          hour      = 0;
          min       = 0;
          sec       = 0;
          date_flag = 0x17;
        }
        return encoded( { enable_byte( set, disabled ),
                          uint8_t( y - 1900 ),
                          uint8_t( m ),
                          uint8_t( d ),
                          dow,
                          uint8_t( hour ),
                          uint8_t( min ),
                          uint8_t( sec ),
                          date_flag } );
      }

      // Up to three periods "hh:mm-hh:mm"; what doesn't parse (like the dump's "##:##-##:##")
      // stays unused (0x80).
      EncodedValue encode_time_program( const std::string& text ) {
        int h1s = 0x80, m1s = 0, h2s = 0x80, m2s = 0, h3s = 0x80, m3s = 0;
        int h1e = 0x80, m1e = 0, h2e = 0x80, m2e = 0, h3e = 0x80, m3e = 0;
        if( sscanf( text.c_str(),
                    "%d:%d-%d:%d%*c%d:%d-%d:%d%*c%d:%d-%d:%d",
                    &h1s, &m1s, &h1e, &m1e, &h2s, &m2s, &h2e, &m2e, &h3s, &m3s, &h3e, &m3e ) < 4 ) {
          return invalid( "not a time program (hh:mm-hh:mm, up to three periods)" );
        }
        return encoded( { uint8_t( h1s ), uint8_t( m1s ), uint8_t( h1e ), uint8_t( m1e ),
                          uint8_t( h2s ), uint8_t( m2s ), uint8_t( h2e ), uint8_t( m2e ),
                          uint8_t( h3s ), uint8_t( m3s ), uint8_t( h3e ), uint8_t( m3e ) } );
      }

    } // namespace

    EncodedValue encode_value( const SetSpec& set, const ValueSpec& value, const std::string& text ) {
      if( text.empty() ) {
        return invalid( "empty value, \"---\" disables" );
      }
      switch( set.format ) {
        case SetFormat::None:
          return invalid( "BSB-LAN can't set this parameter" );
        case SetFormat::Number:
        case SetFormat::Enum:
          return encode_number( set, value, text );
        case SetFormat::DWord:
          return encode_dword( set, text );
        case SetFormat::HourMinutes:
          return encode_hour_minutes( set, text );
        case SetFormat::String:
          return encode_string( text );
        case SetFormat::SInt1000:
          return encode_word( set, 1000.0f, text );
        case SetFormat::Temperature:
          return encode_word( set, value.operand, text );
        case SetFormat::Year:
        case SetFormat::DayMonth:
        case SetFormat::TimeOfDay:
        case SetFormat::VacationProgram:
        case SetFormat::DateTime:
          return encode_date_time( set, text );
        case SetFormat::TimeProgram:
          return encode_time_program( text );
      }
      return invalid( "unknown set format" ); // unreachable, all formats are handled above
    }

  } // namespace bsb
} // namespace esphome
