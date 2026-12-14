// Host-side tests for the BSB-LAN compatible value encoder.
// Expected payloads follow BSB-LAN's set() (BSB_LAN.ino); round trips go through the decoder.

#include "bsbValueDecoder.h"
#include "bsbValueEncoder.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace esphome::bsb;

namespace {

  int failures = 0;

  std::string hex( const std::vector< uint8_t >& bytes ) {
    std::string text;
    char        byte[4];
    for( const uint8_t b : bytes ) {
      snprintf( byte, sizeof( byte ), "%02X ", b );
      text += byte;
    }
    return text;
  }

  void expect_payload( const char* name, const EncodedValue& actual, const std::vector< uint8_t >& expected ) {
    if( !actual.error.empty() || actual.payload != expected ) {
      std::printf( "FAIL %s: expected %s, got %s(error \"%s\")\n", name, hex( expected ).c_str(), hex( actual.payload ).c_str(),
                   actual.error.c_str() );
      failures++;
    }
  }

  void expect_invalid( const char* name, const EncodedValue& actual ) {
    if( actual.error.empty() ) {
      std::printf( "FAIL %s: expected an error, got %s\n", name, hex( actual.payload ).c_str() );
      failures++;
    }
  }

  // The answer to a query carries the enable byte as 0 (set) or non-zero (disabled), not the
  // enable byte of the SET telegram.
  void expect_round_trip( const char* name, const SetSpec& set, const ValueSpec& value, const std::string& text ) {
    const EncodedValue encoded = encode_value( set, value, text );
    if( !encoded.error.empty() ) {
      std::printf( "FAIL %s: \"%s\" not encoded: %s\n", name, text.c_str(), encoded.error.c_str() );
      failures++;
      return;
    }
    std::vector< uint8_t > answer = encoded.payload;
    if( set.format != SetFormat::TimeProgram && set.format != SetFormat::String ) {
      answer[0] = answer[0] == set.enable_byte ? 0x00 : 0x01;
    }
    const DecodedValue decoded = decode_value( value, 123, false, answer );
    if( decoded.error != DecodedValue::NoError || decoded.text != text ) {
      std::printf( "FAIL %s: \"%s\" decoded as \"%s\" (error %u)\n", name, text.c_str(), decoded.text.c_str(), decoded.error );
      failures++;
    }
  }

  constexpr uint16_t   E5057Values[] = { 0, 1, 2 };
  constexpr EnumValues E5057         = { E5057Values, 3 };
  constexpr uint16_t   OnOffValues[] = { 0, 1 };
  constexpr EnumValues OnOff         = { OnOffValues, 2 };

  // The parameters that differed after the mainboard swap of an LMS15.
  constexpr ValueSpec Percent       = { ValueFormat::Byte, 1.0f, 0, nullptr };          // 750 VT_PERCENT
  constexpr SetSpec   PercentSet    = { SetFormat::Number, 6, 1 };
  constexpr ValueSpec OnOffChoice   = { ValueFormat::Choice, 1.0f, 0, &OnOff };         // 2550 VT_ONOFF
  constexpr SetSpec   OnOffSet      = { SetFormat::Number, 1, 1 };
  constexpr ValueSpec Temperature   = { ValueFormat::FixPoint, 64.0f, 1, nullptr };     // 5024 VT_TEMP
  constexpr SetSpec   TemperatureSet = { SetFormat::Temperature, 1, 0 };
  constexpr ValueSpec HourMinutes   = { ValueFormat::HourMinutes, 1.0f, 0, nullptr };   // 1644 VT_HOUR_MINUTES_N
  constexpr SetSpec   HourMinutesSet = { SetFormat::HourMinutes, 6, 0 };
  constexpr ValueSpec Enum5057      = { ValueFormat::Enum, 1.0f, 0, &E5057 };           // 5057 VT_ENUM
  constexpr SetSpec   EnumSet       = { SetFormat::Enum, 1, 1 };

  constexpr ValueSpec TempShort5    = { ValueFormat::FixPointByte, 2.0f, 1, nullptr };  // VT_TEMP_SHORT5
  constexpr SetSpec   ByteSet       = { SetFormat::Number, 1, 1 };
  constexpr ValueSpec SignedWord    = { ValueFormat::SignedWord, 1.0f, 0, nullptr };    // VT_SINT
  constexpr SetSpec   SignedWordSet = { SetFormat::Number, 6, 2 };
  constexpr ValueSpec Hours         = { ValueFormat::DWord, 3600.0f, 0, nullptr };      // VT_HOURS
  constexpr SetSpec   HoursSet      = { SetFormat::Number, 1, 4 };
  constexpr ValueSpec DWord         = { ValueFormat::DWord, 1.0f, 0, nullptr };         // VT_DWORD
  constexpr SetSpec   DWordSet      = { SetFormat::DWord, 1, 0 };
  constexpr ValueSpec TimeProgram   = { ValueFormat::TimeProgram, 1.0f, 0, nullptr };
  constexpr SetSpec   TimeProgramSet = { SetFormat::TimeProgram, 8, 0 };
  constexpr ValueSpec DayMonth      = { ValueFormat::DayMonth, 1.0f, 0, nullptr };      // VT_VACATIONPROG
  constexpr SetSpec   VacationSet   = { SetFormat::VacationProgram, 6, 0 };
  constexpr ValueSpec DateTime      = { ValueFormat::DateTime, 1.0f, 0, nullptr };
  constexpr SetSpec   DateTimeSet   = { SetFormat::DateTime, 1, 0 };
  constexpr ValueSpec String        = { ValueFormat::String, 1.0f, 0, nullptr };
  constexpr SetSpec   StringSet     = { SetFormat::String, 8, 0 };
  constexpr SetSpec   NoSet         = { SetFormat::None, 0, 0 };

  void test_parameters_after_the_swap() {
    expect_payload( "750 30 %", encode_value( PercentSet, Percent, "30" ), { 0x06, 30 } );
    expect_payload( "750 disabled", encode_value( PercentSet, Percent, "---" ), { 0x05, 0 } );
    expect_payload( "2550 on", encode_value( OnOffSet, OnOffChoice, "1" ), { 0x01, 0x01 } );
    expect_payload( "5024 10 K", encode_value( TemperatureSet, Temperature, "10.0" ), { 0x01, 0x02, 0x80 } );
    expect_payload( "1644 17:30", encode_value( HourMinutesSet, HourMinutes, "17:30" ), { 0x06, 17, 30 } );
    expect_payload( "5057 2", encode_value( EnumSet, Enum5057, "2" ), { 0x01, 0x02 } );
  }

  void test_numbers() {
    expect_payload( "fraction rounded", encode_value( ByteSet, TempShort5, "21.5" ), { 0x01, 43 } );
    expect_payload( "negative word", encode_value( SignedWordSet, SignedWord, "-3" ), { 0x06, 0xFF, 0xFD } );
    expect_payload( "hours in seconds", encode_value( HoursSet, Hours, "24" ), { 0x01, 0x00, 0x01, 0x51, 0x80 } );
    expect_payload( "temperature negative", encode_value( TemperatureSet, Temperature, "-1.5" ), { 0x01, 0xFF, 0xA0 } );
    expect_payload( "temperature disabled", encode_value( TemperatureSet, Temperature, "---" ), { 0x00, 0x00, 0x00 } );
    expect_payload( "enum disabled as the dump shows it", encode_value( EnumSet, Enum5057, "65535" ), { 0x00, 0xFF } );
    expect_payload( "dword", encode_value( DWordSet, DWord, "70000" ), { 0x01, 0x00, 0x01, 0x11, 0x70 } );

    expect_invalid( "garbage", encode_value( PercentSet, Percent, "abc" ) );
    expect_invalid( "trailing garbage", encode_value( PercentSet, Percent, "30%" ) );
    expect_invalid( "empty", encode_value( PercentSet, Percent, "" ) );
    expect_invalid( "byte overflow", encode_value( PercentSet, Percent, "256" ) );
    expect_invalid( "word underflow", encode_value( SignedWordSet, SignedWord, "-32769" ) );
    expect_invalid( "not in enum", encode_value( EnumSet, Enum5057, "3" ) );
    expect_invalid( "choice not in enum", encode_value( OnOffSet, OnOffChoice, "2" ) );
    expect_invalid( "dword negative", encode_value( DWordSet, DWord, "-1" ) );
    expect_invalid( "not settable", encode_value( NoSet, Percent, "1" ) );
  }

  void test_times_and_strings() {
    expect_payload( "hour minutes disabled as the dump shows it", encode_value( HourMinutesSet, HourMinutes, "--:--" ), { 0x05, 0, 0 } );
    expect_invalid( "hour minutes out of range", encode_value( HourMinutesSet, HourMinutes, "24:00" ) );
    expect_invalid( "hour minutes garbage", encode_value( HourMinutesSet, HourMinutes, "17:30x" ) );

    expect_payload( "time program as the dump shows it",
                    encode_value( TimeProgramSet, TimeProgram, "06:00-22:00 ##:##-##:## ##:##-##:##" ),
                    { 6, 0, 22, 0, 0x80, 0, 0x80, 0, 0x80, 0, 0x80, 0 } );
    expect_invalid( "time program garbage", encode_value( TimeProgramSet, TimeProgram, "morgens" ) );

    expect_payload( "vacation", encode_value( VacationSet, DayMonth, "24.12." ), { 0x06, 0, 12, 24, 0, 0, 0, 0, 0x17 } );
    expect_payload(
      "date time", encode_value( DateTimeSet, DateTime, "10.11.2024 13:05:09" ), { 0x01, 124, 11, 10, 7, 13, 5, 9, 0x00 } );
    expect_payload( "string", encode_value( StringSet, String, "0815" ), { '0', '8', '1', '5', 0 } );
    expect_invalid( "string too long", encode_value( StringSet, String, "0123456789012345678901" ) );
  }

  void test_round_trips() {
    expect_round_trip( "percent", PercentSet, Percent, "30" );
    expect_round_trip( "percent disabled", PercentSet, Percent, "---" );
    expect_round_trip( "on off", OnOffSet, OnOffChoice, "1" );
    expect_round_trip( "temperature", TemperatureSet, Temperature, "55.0" );
    expect_round_trip( "temperature fraction", TemperatureSet, Temperature, "20.5" );
    expect_round_trip( "temperature short", ByteSet, TempShort5, "21.5" );
    expect_round_trip( "signed word", SignedWordSet, SignedWord, "-3" );
    expect_round_trip( "hours", HoursSet, Hours, "24" );
    expect_round_trip( "hour minutes", HourMinutesSet, HourMinutes, "17:30" );
    expect_round_trip( "hour minutes disabled", HourMinutesSet, HourMinutes, "--:--" );
    expect_round_trip( "enum", EnumSet, Enum5057, "2" );
    expect_round_trip( "time program", TimeProgramSet, TimeProgram, "07:00-22:30 ##:##-##:## ##:##-##:##" );
    expect_round_trip( "time program three periods", TimeProgramSet, TimeProgram, "05:30-08:00 11:45-13:15 17:00-23:59" );
    expect_round_trip( "vacation", VacationSet, DayMonth, "24.12." );
  }

} // namespace

int
main() {
  test_parameters_after_the_swap();
  test_numbers();
  test_times_and_strings();
  test_round_trips();
  if( failures == 0 ) {
    std::printf( "All value encoder tests passed\n" );
  }
  return failures == 0 ? 0 : 1;
}
