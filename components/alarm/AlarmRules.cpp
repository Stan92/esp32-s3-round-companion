// ============================================================================
// AlarmRules.cpp — Les règles des réveils (voir AlarmRules.h)
// ============================================================================
#include "AlarmRules.h"

namespace rond::alarm {

    namespace {
        constexpr uint8_t kFormat = 1;
    }

    void Fix(Alarm& alarm)
    {
        if (alarm.hour > 23)
        {
            alarm.hour = 7;
        }

        if (alarm.minute > 59)
        {
            alarm.minute = 0;
        }

        alarm.days &= kEveryDay;
        if (alarm.sound != Sound::Radio && alarm.sound != Sound::Melody)
        {
            alarm.sound = Sound::Melody;
        }
    }

    void Pack(const Alarm (&alarms)[kAlarmCount], uint8_t (&blob)[kBlobSize])
    {
        blob[0] = kFormat;
        for (int i = 0; i < kAlarmCount; i++)
        {
            uint8_t* bytes = blob + 1 + i * kBytesPerAlarm;
            bytes[0] = alarms[i].enabled ? 1 : 0;
            bytes[1] = alarms[i].hour;
            bytes[2] = alarms[i].minute;
            bytes[3] = alarms[i].days;
            bytes[4] = static_cast<uint8_t>(alarms[i].sound);
        }
    }

    bool Unpack(const uint8_t* blob, size_t size, Alarm (&alarms)[kAlarmCount])
    {
        if (size != kBlobSize || blob[0] != kFormat)
        {
            return false;
        }

        for (int i = 0; i < kAlarmCount; i++)
        {
            const uint8_t* bytes = blob + 1 + i * kBytesPerAlarm;
            alarms[i] = {bytes[0] != 0, bytes[1], bytes[2], bytes[3], static_cast<Sound>(bytes[4])};
            Fix(alarms[i]);
        }

        return true;
    }

    bool RingsAt(const Alarm& alarm, const std::tm& now)
    {
        if (!alarm.enabled || alarm.hour != now.tm_hour || alarm.minute != now.tm_min)
        {
            return false;
        }

        if (alarm.days == kOnce)
        {
            return true;
        }

        // tm_wday compte à partir du dimanche (0) ; notre masque à partir du lundi.
        const int day = (now.tm_wday + 6) % 7;
        return (alarm.days & (1 << day)) != 0;
    }

    std::string DaysText(uint8_t days)
    {
        switch (days & kEveryDay)
        {
            case kOnce:     return "Une fois";
            case kWeekdays: return "Lun – ven";
            case kWeekend:  return "Sam, dim";
            case kEveryDay: return "Tous les jours";
            default: break;
        }

        // Un choix libre (fait depuis l'application web) : les jours en abrégé.
        static const char* const kShort[7] = {"Lu", "Ma", "Me", "Je", "Ve", "Sa", "Di"};
        std::string text;
        for (int day = 0; day < 7; day++)
        {
            if ((days & (1 << day)) != 0)
            {
                text += text.empty() ? "" : " ";
                text += kShort[day];
            }
        }

        return text;
    }

    uint8_t NextDaysPreset(uint8_t days)
    {
        switch (days & kEveryDay)
        {
            case kWeekdays: return kEveryDay;
            case kEveryDay: return kWeekend;
            case kWeekend:  return kOnce;
            default:        return kWeekdays;   // « une fois », ou un choix libre
        }
    }

} // namespace rond::alarm
