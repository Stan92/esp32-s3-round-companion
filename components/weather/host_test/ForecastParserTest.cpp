// ============================================================================
// ForecastParserTest.cpp — Essai de la lecture des réponses météo sur PC
// ============================================================================
// Les réponses ci-dessous ont la forme de celles des services, avec des valeurs
// inventées. Lancement de tous les tests : bash host_test/run.sh
// ============================================================================
#include "Check.h"
#include "ForecastParser.h"

using namespace rond::weather;
using rond::test::Check;

// Une réponse d'Open-Meteo. Les « _units » portent les mêmes clés que les valeurs :
// c'est le piège que la lecture doit éviter.
// R"( … )" : un texte brut, sans échappement (≈ """ … """ en C#).
static std::string Forecast(const std::string& current, const std::string& daily)
{
    return R"({"latitude":48.86,"longitude":2.36,)"
           R"("current_units":{"temperature_2m":"°C","weather_code":"wmo code","is_day":""},)"
           R"("current":{)" + current + R"(},)"
           R"("daily_units":{"weather_code":"wmo code","temperature_2m_max":"°C"},)"
           R"("daily":{)" + daily + "}}";
}

static const std::string kCurrent = R"("time":"2026-01-05T10:00","temperature_2m":-3.6,"weather_code":71,"is_day":0)";
static const std::string kDaily = R"("time":["a","b","c"],"weather_code":[0,61,95],"temperature_2m_max":[5.4,7.5,-0.6],)"
                                  R"("temperature_2m_min":[-2.4,0.2,-8.0],"precipitation_probability_max":[0,80,55])";

static void TestForecast()
{
    Weather weather;
    Check(ParseForecast(Forecast(kCurrent, kDaily), weather), "reponse complete : lue");
    Check(weather.temperature == -4, "temperature negative arrondie au plus proche");
    Check(weather.sky == Sky::Snow && !weather.isDay, "neige, de nuit");
    Check(weather.dayCount == 3, "trois jours");
    Check(weather.days[0].sky == Sky::Clear && weather.days[0].high == 5 && weather.days[0].low == -2, "premier jour");
    Check(weather.days[1].sky == Sky::Rain && weather.days[1].high == 8 && weather.days[1].rainPercent == 80, "deuxieme jour");
    Check(weather.days[2].sky == Sky::Storm && weather.days[2].low == -8, "troisieme jour");

    // Pluie annoncée mais très improbable : un ciel couvert. Le seuil est à 30 %.
    const std::string doubtful = R"("weather_code":[61,71,61],"temperature_2m_max":[1,1,1],"temperature_2m_min":[0,0,0],)"
                                 R"("precipitation_probability_max":[29,5,30])";
    Check(ParseForecast(Forecast(kCurrent, doubtful), weather), "pluie improbable : lue");
    Check(weather.days[0].sky == Sky::Clouds && weather.days[1].sky == Sky::Clouds, "sous le seuil : couvert");
    Check(weather.days[2].sky == Sky::Rain, "au seuil : pluie");
}

static void TestDamagedForecast()
{
    Weather weather;
    weather.temperature = 21;
    Check(!ParseForecast("", weather), "reponse vide : refusee");
    Check(!ParseForecast("<html>502 Bad Gateway</html>", weather), "page d'erreur : refusee");
    Check(!ParseForecast(R"({"error":true,"reason":"limite"})", weather), "erreur du service : refusee");
    Check(!ParseForecast(Forecast(R"("weather_code":3)", kDaily), weather), "sans temperature : refusee");
    Check(!ParseForecast(Forecast(R"("temperature_2m":null,"weather_code":3)", kDaily), weather), "temperature nulle : refusee");
    Check(weather.temperature == 21, "une reponse refusee ne change pas la meteo");

    // Le moment présent suffit : les jours manquants sont seulement absents.
    Check(ParseForecast(Forecast(R"("temperature_2m":12,"weather_code":3)", ""), weather) && weather.dayCount == 0,
          "sans previsions : lue, zero jour");
    Check(weather.isDay, "jour ou nuit inconnu : jour");

    const std::string holes = R"("weather_code":[0,1,2],"temperature_2m_max":[5,6,7],"temperature_2m_min":[1,2,3],)"
                              R"("precipitation_probability_max":[10,null,20])";
    Check(ParseForecast(Forecast(kCurrent, holes), weather) && weather.dayCount == 1, "un trou : on s'arrete avant");

    // Une réponse coupée n'importe où ne doit ni planter ni lire hors du texte :
    // l'option -fsanitize du script arrêterait le programme.
    const std::string whole = Forecast(kCurrent, kDaily);
    for (size_t length = 0; length < whole.size(); length++)
    {
        Weather cut;
        ParseForecast(std::string(whole, 0, length), cut);
        Check(cut.dayCount >= 0 && cut.dayCount <= Weather::kDays, "reponse coupee : nombre de jours raisonnable");
    }
}

static Sky SkyOf(int code)
{
    Weather weather;
    ParseForecast(Forecast(R"("temperature_2m":1,"weather_code":)" + std::to_string(code), ""), weather);
    return weather.sky;
}

static void TestSky()
{
    Check(SkyOf(0) == Sky::Clear && SkyOf(1) == Sky::Clear, "0 et 1 : degage");
    Check(SkyOf(2) == Sky::Clouds && SkyOf(3) == Sky::Clouds, "2 et 3 : nuages");
    Check(SkyOf(45) == Sky::Fog && SkyOf(48) == Sky::Fog, "45 et 48 : brouillard");
    Check(SkyOf(51) == Sky::Rain && SkyOf(67) == Sky::Rain && SkyOf(80) == Sky::Rain && SkyOf(82) == Sky::Rain, "bruine, pluie, averses");
    Check(SkyOf(71) == Sky::Snow && SkyOf(77) == Sky::Snow && SkyOf(85) == Sky::Snow && SkyOf(86) == Sky::Snow, "neige");
    Check(SkyOf(95) == Sky::Storm && SkyOf(99) == Sky::Storm, "orage");
    Check(SkyOf(20) == Sky::Clouds, "code inattendu : nuages");
}

static void TestLocation()
{
    Location location;
    Check(ParseLocation(R"({"success":true,"city":"Orléans","latitude":47.9,"longitude":1.9})", true, location), "position lue");
    Check(location.latitude == 47.9 && location.longitude == 1.9, "latitude et longitude");
    Check(location.city == "Orléans", "accent ecrit par son numero");

    Check(ParseLocation(R"({"latitude":"-33.5","longitude":"-70.6"})", false, location), "nombres entre guillemets : lus");
    Check(location.latitude == -33.5 && location.longitude == -70.6, "hemisphere sud, ouest");
    Check(location.city.empty(), "ville absente : vide, pas la precedente");

    Check(!ParseLocation(R"({"success":false,"latitude":47.9,"longitude":1.9})", true, location), "succes faux : refusee");
    Check(!ParseLocation(R"({"latitude":47.9,"longitude":1.9})", true, location), "succes absent : refusee");
    Check(!ParseLocation(R"({"latitude":0,"longitude":0})", false, location), "(0 ; 0) : refusee");
    Check(!ParseLocation(R"({"latitude":91,"longitude":1})", false, location), "latitude impossible : refusee");
    Check(!ParseLocation(R"({"latitude":47.9})", false, location), "sans longitude : refusee");
    Check(!ParseLocation("", false, location), "reponse vide : refusee");
}

int main()
{
    TestForecast();
    TestDamagedForecast();
    TestSky();
    TestLocation();
    return rond::test::Finish("ForecastParser");
}
