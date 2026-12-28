/*
 * What anybody may ask for without an account or a key: picked from a list, it fills in the same fields one could
 * type (own.h). {lat} {lon} are the city of the weather, {lang} {land} {money} go with the language.
 * `every` is in minutes: rates that change once a day are not asked for every five minutes.
 */
#pragma once

#define AIR(what) "https://air-quality-api.open-meteo.com/v1/air-quality?latitude={lat}&longitude={lon}&current=" what
#define SKY(what) "https://api.open-meteo.com/v1/forecast?latitude={lat}&longitude={lon}&timezone=auto&forecast_days=1&daily=" what
#define NOW(what) "https://api.open-meteo.com/v1/forecast?latitude={lat}&longitude={lon}&current=" what
#define RATE(from) "https://api.frankfurter.dev/v1/latest?base=" from "&symbols={money}"
#define COIN(name) "https://api.coinbase.com/v2/prices/" name "-USD/spot"
#define UPBIT(name) "https://api.upbit.com/v1/ticker?markets=KRW-" name
#define STEAM(id) "https://api.steampowered.com/ISteamUserStats/GetNumberOfCurrentPlayers/v1/?appid=" id
/* Neither of the two is written down for others to use, so either may stop one day. */
#define SHARE(code) "https://query1.finance.yahoo.com/v8/finance/chart/" code "?range=1d&interval=1d"
#define SHARE_PATH "chart/result/0/meta/regularMarketPrice"
#define KOREAN_SHARE(code) "https://m.stock.naver.com/api/stock/" code "/basic"
#define QUAKE(least) "https://earthquake.usgs.gov/fdsnws/event/1/query?format=geojson&limit=1&orderby=time&minmagnitude=" least

static const struct {
    const char *group; /* the first of a group has its name */
    const char *name, *url, *path, *unit;
    int every;
} READY[] = {
    {"Air and sky", "Fine dust", AIR("pm10"), "current/pm10", " µg/m³", 30},
    {0, "Ultrafine dust", AIR("pm2_5"), "current/pm2_5", " µg/m³", 30},
    {0, "Air quality index", AIR("us_aqi"), "current/us_aqi", "", 30},
    {0, "Ozone", AIR("ozone"), "current/ozone", " µg/m³", 30},
    {0, "UV index", AIR("uv_index"), "current/uv_index", "", 30},
    {0, "Sunrise", SKY("sunrise"), "daily/sunrise/0", "", 180},
    {0, "Sunset", SKY("sunset"), "daily/sunset/0", "", 180},
    {0, "Air pressure", NOW("surface_pressure"), "current/surface_pressure", " hPa", 30},
    {0, "Cloud cover", NOW("cloud_cover"), "current/cloud_cover", "%", 30},
    {0, "Strongest gust", NOW("wind_gusts_10m"), "current/wind_gusts_10m", " km/h", 30},
    {"Money", "US dollar", RATE("USD"), "rates/{money}", " {money}", 180},
    {0, "Euro", RATE("EUR"), "rates/{money}", " {money}", 180},
    {0, "Japanese yen", RATE("JPY"), "rates/{money}", " {money}", 180},
    {0, "Chinese yuan", RATE("CNY"), "rates/{money}", " {money}", 180},
    {0, "Bitcoin in won", UPBIT("BTC"), "0/trade_price", " KRW", 5},
    {0, "Ethereum in won", UPBIT("ETH"), "0/trade_price", " KRW", 5},
    {0, "Bitcoin in dollars", COIN("BTC"), "data/amount", " USD", 5},
    {0, "Ethereum in dollars", COIN("ETH"), "data/amount", " USD", 5},
    {0, "Fear and greed", "https://api.alternative.me/fng/", "data/0/value", " / 100", 180},
    {0, "Gold, an ounce", "https://api.gold-api.com/price/XAU", "price", " USD", 30},
    {0, "Silver, an ounce", "https://api.gold-api.com/price/XAG", "price", " USD", 30},
    {"Stocks", "KOSPI", SHARE("%5EKS11"), SHARE_PATH, "", 5},
    {0, "KOSDAQ", SHARE("%5EKQ11"), SHARE_PATH, "", 5},
    {0, "S&P 500", SHARE("%5EGSPC"), SHARE_PATH, "", 5},
    {0, "Nasdaq", SHARE("%5EIXIC"), SHARE_PATH, "", 5},
    {0, "Samsung Electronics", SHARE("005930.KS"), SHARE_PATH, " KRW", 5},
    {0, "SK hynix", SHARE("000660.KS"), SHARE_PATH, " KRW", 5},
    {0, "Apple", SHARE("AAPL"), SHARE_PATH, " USD", 5},
    {0, "Nvidia", SHARE("NVDA"), SHARE_PATH, " USD", 5},
    {0, "Tesla", SHARE("TSLA"), SHARE_PATH, " USD", 5},
    {"Earth and space", "Latest earthquake", QUAKE("4.5"), "features/0/properties/mag,features/0/properties/place", "", 15},
    {0, "Latest large earthquake", QUAKE("6"), "features/0/properties/mag,features/0/properties/place", "", 30},
    {0, "Space station height", "https://api.wheretheiss.at/v1/satellites/25544", "altitude", " km", 5},
    {0, "Space station place", "https://api.wheretheiss.at/v1/satellites/25544", "latitude,longitude", "", 5},
    {0, "Next rocket launch", "https://ll.thespacedevs.com/2.3.0/launches/upcoming/?limit=1&mode=list&hide_recent_previous=true", "results/0/name", "", 60},
    {0, "Magnetic storms (Kp)", "https://services.swpc.noaa.gov/products/noaa-planetary-k-index.json", "-1/Kp", " / 9", 60},
    {"Words", "Encyclopedia page", "https://{lang}.wikipedia.org/api/rest_v1/page/random/summary", "title,extract", "", 60},
    {0, "Korean quote", "https://korean-advice-open-api.vercel.app/api/advice", "message,author", "", 60},
    {0, "English quote", "https://zenquotes.io/api/random", "0/q,0/a", "", 60},
    {0, "English advice", "https://api.adviceslip.com/advice", "slip/advice", "", 60},
    {0, "Odd fact", "https://uselessfacts.jsph.pl/api/v2/facts/random", "text", "", 60},
    {0, "Cat fact", "https://catfact.ninja/fact", "fact", "", 60},
    {"Days and news", "Next public holiday", "https://date.nager.at/api/v3/NextPublicHolidays/{land}", "0/localName,0/date", "", 360},
    {0, "On TV today", "https://api.tvmaze.com/schedule?country={land}", "0/show/name,0/airtime", "", 180},
    {0, "Top tech story", "https://hn.algolia.com/api/v1/search?tags=front_page&hitsPerPage=1", "hits/0/title", "", 30},
    {"Games and code", "Counter-Strike 2 players", STEAM("730"), "response/player_count", "", 15},
    {0, "PUBG players", STEAM("578080"), "response/player_count", "", 15},
    {0, "Dota 2 players", STEAM("570"), "response/player_count", "", 15},
    {0, "Stardew Valley players", STEAM("413150"), "response/player_count", "", 15},
    {0, "LVGL stars on GitHub", "https://api.github.com/repos/lvgl/lvgl", "stargazers_count", "", 60},
    {0, "Newest Bitcoin block", "https://mempool.space/api/blocks/tip/height", "", "", 15},
};
