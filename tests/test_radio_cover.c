#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "radio_cover.h"

#define ID_A "cb029c785b8d0cd624ddee9d4127ceff"
#define ID_B "0123456789abcdef0123456789abcdef"

// One answer as Deezer's search writes it, the fields this reads and no more.
#define ANSWER(artist, title, id) \
    "{\"title\":\"" title "\",\"artist\":{\"name\":\"" artist "\"},\"album\":{\"md5_image\":\"" id "\"}}"

static bool pick(const char *line, const char *json, char *id)
{
    radio_cover_query_t query;
    if (!radio_cover_split(line, &query)) return false;
    return radio_cover_pick(json, strlen(json), &query, id, RADIO_COVER_ID_LEN + 1U, NULL);
}

static void test_the_line_is_split_and_its_brackets_left_out(void)
{
    radio_cover_query_t query;
    assert(radio_cover_split("Artie Shaw - Jingle Bells [1950] ", &query));
    assert(strcmp(query.artist, "Artie Shaw") == 0 && strcmp(query.track, "Jingle Bells") == 0);
    assert(radio_cover_split("Bukatara / Khaynus - Angels (by Morandi)", &query));
    assert(strcmp(query.artist, "Bukatara / Khaynus") == 0 && strcmp(query.track, "Angels") == 0);
    // An en dash, and the first dash only: the title may have one of its own.
    assert(radio_cover_split("Кино \xE2\x80\x93 Группа крови", &query));
    assert(strcmp(query.artist, "Кино") == 0 && strcmp(query.track, "Группа крови") == 0);
    assert(radio_cover_split("A - B - C", &query));
    assert(strcmp(query.artist, "A") == 0 && strcmp(query.track, "B - C") == 0);
    // No dash, or an empty half: nothing to look for.
    assert(!radio_cover_split("Реклама", &query));
    assert(!radio_cover_split(" - Title", &query));
    assert(!radio_cover_split("Artist - (live)", &query));
    assert(!radio_cover_split("Hyphen-ated-word", &query));
}

static void test_the_search_is_encoded(void)
{
    radio_cover_query_t query;
    char path[256];
    assert(radio_cover_split("Земфира - Хочешь?", &query));
    assert(radio_cover_search_path(&query, path, sizeof(path)) > 0U);
    assert(strcmp(path, "/search?q=%D0%97%D0%B5%D0%BC%D1%84%D0%B8%D1%80%D0%B0%20"
                        "%D0%A5%D0%BE%D1%87%D0%B5%D1%88%D1%8C%3F&limit=5") == 0);
    // Too long for the buffer is nothing, not half a query.
    assert(radio_cover_search_path(&query, path, 20U) == 0U && path[0] == '\0');
    char image[96];
    assert(radio_cover_image_path(ID_A, 160U, image, sizeof(image)) > 0U);
    assert(strcmp(image, "/images/cover/" ID_A "/160x160-000000-80-0-0.jpg") == 0);
    assert(radio_cover_image_path("../../etc", 160U, image, sizeof(image)) == 0U);
}

static void test_only_the_song_itself_is_taken(void)
{
    char id[RADIO_COVER_ID_LEN + 1U];
    // The orchestra's cover version first, the band's second.
    const char *cigar = "{\"data\":[" ANSWER("The London Orion Orchestra", "Have a Cigar", ID_B) ","
                        ANSWER("Pink Floyd", "Have a Cigar", ID_A) "]}";
    assert(pick("Pink Floyd - Have A Cigar", cigar, id) && strcmp(id, ID_A) == 0);
    // "Surname, Name" in capitals.
    const char *leps = "{\"data\":[" ANSWER("Григорий Лепс", "Кони привередливые", ID_A) "]}";
    assert(pick("ЛЕПС, ГРИГОРИЙ - КОНИ ПРИВЕРЕДЛИВЫЕ", leps, id) && strcmp(id, ID_A) == 0);
    // "The", and Ё written as Е.
    const char *jtq = "{\"data\":[" ANSWER("James Taylor Quartet", "After The Dance", ID_A) "]}";
    assert(pick("After the dance - THE JAMES TAYLOR QUARTET", jtq, id));
    const char *roses = "{\"data\":[" ANSWER("Алла Пугачёва", "Миллион алых роз", ID_A) "]}";
    assert(pick("Алла Пугачева - Миллион алых роз", roses, id));
    // Title first, as Radio Montmartre writes it.
    const char *ferrat = "{\"data\":[" ANSWER("Jean Ferrat", "Que serais-je sans toi", ID_B) ","
                         ANSWER("Jean Ferrat", "Regarde-toi Paname", ID_A) "]}";
    assert(pick("Regarde-Toi Paname - JEAN FERRAT", ferrat, id) && strcmp(id, ID_A) == 0);
    // Two artists on the line, one in the answer.
    const char *angels = "{\"data\":[" ANSWER("Bukatara", "Angels", ID_A) "]}";
    assert(pick("Bukatara / Khaynus - Angels (by Morandi)", angels, id));
    // Marks a station in capitals leaves off.
    const char *helian = "{\"data\":[" ANSWER("Jacques H\u00e9lian et son orchestre", "Fleur De Paris", ID_A) "]}";
    assert(pick("Fleur De Paris - JACQUES HELIAN", helian, id));
    const char *bjork = "{\"data\":[" ANSWER("Bj\u00f6rk", "Hyperballad", ID_A) "]}";
    assert(pick("Bjork - Hyperballad", bjork, id));
    // The first of several artists is enough while the title is the same.
    const char *stereo = "{\"data\":[" ANSWER("Coopex, Donovan's Playground, Lujavo & Britt", "Stereo Love", ID_A) "]}";
    assert(pick("Coopex / Donovan's Playground / Lari, Britt - Stereo Love (by Edward Maya)", stereo, id));
    // An artist the station cut short.
    const char *dark = "{\"data\":[" ANSWER("I Love You But I've Chosen Darkness", "We Choose Faces", ID_A) "]}";
    assert(pick("I Love You But I've Chosen Dar - We Choose Faces", dark, id));
    // Ё written as Е and a combining diaeresis, in the title and the name.
    const char *cat = "{\"data\":[" ANSWER("Андрей Миронов", "Песня че\u0308рного кота", ID_A) "]}";
    assert(pick("МИРОНОВ, АНДРЕЙ - ПЕСНЯ ЧЕРНОГО КОТА", cat, id));
    // Й written as И and a combining breve, as Apple does.
    const char *bereg = "{\"data\":[" ANSWER("\u0410\u043b\u0435\u043a\u0441\u0430\u043d\u0434\u0440 \u042e\u0440\u043f\u0430\u043b\u043e\u0432", "\u0422\u0440\u0435\u0442\u0438\u0438\u0306 \u0431\u0435\u0440\u0435\u0433", ID_A) "]}";
    assert(pick("ЮРПАЛОВ, АЛЕКСАНДР - ТРЕТИЙ БЕРЕГ", bereg, id));
    const char *pugacheva = "{\"data\":[" ANSWER("Алла Пугаче\u0308ва", "Арлекино", ID_A) "]}";
    assert(pick("Алла Пугачева - Арлекино", pugacheva, id));
    // A name a letter short, the title first.
    const char *guetary = "{\"data\":[" ANSWER("Georges Gu\u00e9tary", "Place du Tertre", ID_A) "]}";
    assert(pick("Place Du Tertre - GEORGE GU\xC3\xA9TARY", guetary, id));
    // A title the station shortened, by the same artist.
    const char *boxer = "{\"data\":[" ANSWER("Владимир Высоцкий", "Сентиментальный боксёр", ID_A) "]}";
    assert(pick("ВЫСОЦКИЙ, ВЛАДИМИР - БОКСЕР", boxer, id));
    const char *boxer_other = "{\"data\":[" ANSWER("Другой Певец", "Сентиментальный боксёр", ID_A) "]}";
    assert(!pick("ВЫСОЦКИЙ, ВЛАДИМИР - БОКСЕР", boxer_other, id));
    const char *short_word = "{\"data\":[" ANSWER("Кино", "Ты обычно смотришь", ID_A) "]}";
    assert(!pick("Кино - Ты", short_word, id));
    // The answer's own brackets do not stop it.
    const char *remaster = "{\"data\":[" ANSWER("Queen", "Bohemian Rhapsody (Remastered 2011)", ID_A) "]}";
    assert(pick("Queen - Bohemian Rhapsody", remaster, id));
}

static void test_a_near_miss_finds_nothing(void)
{
    char id[RADIO_COVER_ID_LEN + 1U];
    // Another song by the same artist.
    const char *other = "{\"data\":[" ANSWER("Jean Ferrat", "Que serais-je sans toi", ID_A) "]}";
    assert(!pick("Jean Ferrat - La montagne", other, id));
    // The same title by somebody else.
    const char *bells = "{\"data\":[" ANSWER("Shawn Lee's Ping Pong Orchestra", "Jingle Bells", ID_A) "]}";
    assert(!pick("Artie Shaw - Jingle Bells [1950]", bells, id));
    // The first artist alone, but another song.
    const char *coopex = "{\"data\":[" ANSWER("Coopex", "Lonely Days", ID_A) "]}";
    assert(!pick("Coopex / Britt - Stereo Love", coopex, id));
    // A single word is not taken for the start of another.
    const char *kino = "{\"data\":[" ANSWER("Kinoband", "Gruppa krovi", ID_A) "]}";
    assert(!pick("Kin - Gruppa krovi", kino, id));
    // The only answer, a long title, another artist: taken; two answers: not.
    const char *alone = "{\"data\":[" ANSWER("Воскресение", "Когда поймешь умом", ID_A) "]}";
    assert(pick("НИКОЛЬСКИЙ, КОНСТАНТИН - КОГДА ПОЙМЕШЬ УМОМ", alone, id) && strcmp(id, ID_A) == 0);
    const char *two = "{\"data\":[" ANSWER("Воскресение", "Когда поймешь умом", ID_A) ","
                      ANSWER("Кто-то", "Другое", ID_B) "]}";
    assert(!pick("НИКОЛЬСКИЙ, КОНСТАНТИН - КОГДА ПОЙМЕШЬ УМОМ", two, id));
    // A station's slogan.
    const char *europa = "{\"data\":[" ANSWER("Europa", "Music", ID_A) "]}";
    assert(!pick("Европа Плюс - Лучшая музыка", europa, id));
    // Nothing at all, broken, or a picture id that is not one.
    assert(!pick("Pink Floyd - Have A Cigar", "{\"data\":[]}", id));
    assert(!pick("Pink Floyd - Have A Cigar", "{\"error\":{\"code\":4}}", id));
    assert(!pick("Pink Floyd - Have A Cigar", "{\"data\":[", id));
    const char *bad_id = "{\"data\":[" ANSWER("Pink Floyd", "Have a Cigar", "../x") "]}";
    assert(!pick("Pink Floyd - Have A Cigar", bad_id, id));
}

static char *read_fixture(const char *path, size_t *length)
{
    FILE *file = fopen(path, "rb");
    assert(file != NULL);
    fseek(file, 0, SEEK_END);
    const long size = ftell(file);
    rewind(file);
    char *bytes = malloc((size_t)size);
    assert(bytes != NULL && fread(bytes, 1U, (size_t)size, file) == (size_t)size);
    fclose(file);
    *length = (size_t)size;
    return bytes;
}

/* Deezer's answers as they came on 2026-12-25, every field of them: the
 * letters as \u escapes, the slashes escaped, numbers, booleans and nested
 * objects to step over. */
static void test_deezer_s_own_answers(void)
{
    char id[RADIO_COVER_ID_LEN + 1U];
    radio_cover_query_t query;
    size_t length = 0U;
    char *json = read_fixture("tests/fixtures/deezer_search_leps.json", &length);
    assert(radio_cover_split("ЛЕПС, ГРИГОРИЙ - КОНИ ПРИВЕРЕДЛИВЫЕ", &query));
    uint32_t song_ms = 0U;
    assert(radio_cover_pick(json, length, &query, id, sizeof(id), &song_ms));
    assert(strcmp(id, "7bb68376cca7f6db7035209d9af656aa") == 0);
    // Deezer's length is in seconds.
    assert(song_ms == 417000U);
    // Cut anywhere, it is refused rather than read past.
    for (size_t cut = 0U; cut < length; cut += 97U) {
        (void)radio_cover_pick(json, cut, &query, id, sizeof(id), NULL);
    }
    free(json);
    json = read_fixture("tests/fixtures/deezer_search_pink_floyd.json", &length);
    assert(radio_cover_split("Pink Floyd - Have A Cigar", &query));
    assert(radio_cover_pick(json, length, &query, id, sizeof(id), NULL));
    assert(strcmp(id, "cb029c785b8d0cd624ddee9d4127ceff") == 0);
    assert(radio_cover_split("Pink Floyd - Money", &query));
    assert(!radio_cover_pick(json, length, &query, id, sizeof(id), NULL));
    free(json);
}

#define ITUNES(artist, title, art) \
    "{\"wrapperType\":\"track\",\"artistName\":\"" artist "\",\"trackName\":\"" title \
    "\",\"trackId\":1,\"artworkUrl100\":\"" art "\"}"

static void test_itunes_as_the_second_catalogue(void)
{
    radio_cover_query_t query;
    char url[RADIO_COVER_URL_MAX];
    char path[256];
    assert(radio_cover_split("Кино - Группа крови", &query));
    assert(radio_cover_itunes_search_path(&query, path, sizeof(path)) > 0U);
    assert(strcmp(path, "/search?term=%D0%9A%D0%B8%D0%BD%D0%BE%20%D0%93%D1%80%D1%83%D0%BF%D0%BF"
                        "%D0%B0%20%D0%BA%D1%80%D0%BE%D0%B2%D0%B8&media=music&entity=song&limit=5"
                        "&country=ru") == 0);
    // A Latin line keeps the default store.
    radio_cover_query_t latin;
    assert(radio_cover_split("Pink Floyd - Money", &latin));
    assert(radio_cover_itunes_search_path(&latin, path, sizeof(path)) > 0U);
    assert(strstr(path, "country") == NULL);

    size_t length = 0U;
    char *json = read_fixture("tests/fixtures/itunes_search_pink_floyd.json", &length);
    assert(radio_cover_split("Pink Floyd - Have A Cigar", &query));
    uint32_t song_ms = 0U;
    assert(radio_cover_pick_itunes(json, length, &query, 160U, url, sizeof(url), &song_ms));
    assert(song_ms == 307400U);
    assert(strcmp(url, "http://is1-ssl.mzstatic.com/image/thumb/Music211/v4/aa/e0/ab/"
                       "aae0ab6a-d906-a189-81bf-70b56aa43f7a/886445635843.jpg/160x160bb.jpg") == 0);
    assert(radio_cover_split("Pink Floyd - Money", &query));
    assert(!radio_cover_pick_itunes(json, length, &query, 160U, url, sizeof(url), NULL));
    free(json);

    // The song, but a picture from anywhere but Apple's artwork is not fetched.
    assert(radio_cover_split("Queen - Bohemian Rhapsody", &query));
    const char *elsewhere = "{\"resultCount\":2,\"results\":["
        ITUNES("Queen", "Bohemian Rhapsody", "https://evil.example.com/a/100x100bb.jpg") ","
        ITUNES("Queen", "Bohemian Rhapsody", "https://is1-ssl.mzstatic.com.evil.com/a/100x100bb.jpg") ","
        ITUNES("Queen", "Bohemian Rhapsody", "https://is3-ssl.mzstatic.com/a b/100x100bb.jpg") "]}";
    assert(!radio_cover_pick_itunes(elsewhere, strlen(elsewhere), &query, 160U, url, sizeof(url), NULL));
    const char *apple = "{\"results\":["
        ITUNES("Queen", "Bohemian Rhapsody", "https://is3-ssl.mzstatic.com/x/y.jpg/100x100bb.jpg") "]}";
    assert(radio_cover_pick_itunes(apple, strlen(apple), &query, 160U, url, sizeof(url), NULL));
    assert(strcmp(url, "http://is3-ssl.mzstatic.com/x/y.jpg/160x160bb.jpg") == 0);
    // Deezer's reading does not take Apple's answer, nor the other way round.
    char id[RADIO_COVER_ID_LEN + 1U];
    assert(!radio_cover_pick(apple, strlen(apple), &query, id, sizeof(id), NULL));
}

static void test_matching_another_catalogue_s_answer(void)
{
    radio_cover_query_t query;
    assert(radio_cover_split("АГУТИН, ЛЕОНИД - ПЕСНЯ О ШОФЕРЕ", &query));
    assert(radio_cover_matches(&query, "Леонид Агутин", "Песня о шофёре"));
    assert(!radio_cover_matches(&query, "Леонид Агутин", "Хоп хей лала лей"));
    assert(!radio_cover_matches(&query, "Анжелика Варум", "Песня о шофёре"));
    // The name in the other alphabet.
    assert(radio_cover_split("ЛЕОНТЬЕВ, ВАЛЕРИЙ - ТЫ МЕНЯ НЕ ЗАБЫВАЙ", &query));
    assert(radio_cover_matches(&query, "Valeriy Leontiev", "Ты меня не забывай"));
    assert(radio_cover_matches(&query, "Valery Leontyev", "Ты меня не забывай"));
    assert(!radio_cover_matches(&query, "Valeriy Meladze", "Ты меня не забывай"));
    assert(radio_cover_split("Кино - Кукушка", &query));
    assert(radio_cover_matches(&query, "Kino", "Кукушка"));
    assert(radio_cover_split("Михаил Шуфутинский - Третье сентября", &query));
    assert(radio_cover_matches(&query, "Mikhail Shufutinsky", "Третье сентября"));
    assert(radio_cover_split("Чайковский - Щелкунчик", &query));
    assert(radio_cover_matches(&query, "Pyotr Chaikovsky", "Щелкунчик"));
    // The only answer, its whole long title, under another name.
    assert(radio_cover_split("НИКОЛЬСКИЙ, КОНСТАНТИН - КОГДА ПОЙМЕШЬ УМОМ", &query));
    assert(!radio_cover_matches(&query, "Воскресение", "Когда поймешь умом"));
    assert(radio_cover_matches_lone(&query, "Когда поймешь умом"));
    assert(!radio_cover_matches_lone(&query, "Когда поймешь"));
    assert(radio_cover_split("Artie Shaw - Jingle Bells", &query));
    assert(!radio_cover_matches_lone(&query, "Jingle Bells"));
    // Artists run together: searched by the first, matched on the line.
    radio_cover_query_t lead;
    assert(radio_cover_split("ПОЛОТНО, АНАТОЛИЙКАРМАНОВ, ФЕДОР - ПОЦЕЛУЙ МЕНЯ УДАЧА", &query));
    assert(radio_cover_lead_query(&query, &lead));
    assert(strcmp(lead.artist, "ПОЛОТНО") == 0 && strcmp(lead.track, "ПОЦЕЛУЙ МЕНЯ УДАЧА") == 0);
    assert(radio_cover_matches(&query, "Анатолий Полотно", "Поцелуй меня, удача! (Remastered)"));
    assert(!radio_cover_matches(&query, "Не Ради Денег", "Поцелуй меня, удача!"));
    // The first artist alone, in the other alphabet.
    assert(radio_cover_split("ВЕТЛИЦКАЯ, НАТАЛЬЯМАЗАЕВ, СЕРГЕЙ - СЛОВА, ЧТО ТЫ НЕ СКАЖЕШЬ", &query));
    assert(radio_cover_matches(&query, "Natalia Vetlitskaya", "Слова, что ты не скажешь"));
    assert(!radio_cover_matches(&query, "Natalia Vetlitskaya", "Глупые мечты"));
    assert(radio_cover_split("Земфира - Хочешь?", &query));
    assert(!radio_cover_lead_query(&query, &lead));
    // Same alphabet both sides: the plain rules only.
    assert(radio_cover_split("Leontiev - Song", &query));
    assert(!radio_cover_matches(&query, "Lantav", "Song"));
}

static void test_a_station_s_own_picture(void)
{
    assert(radio_cover_stream_image("http://img.radioparadise.com/covers/l/9815.jpg"));
    assert(radio_cover_stream_image("http://example.com/a.PNG?size=500"));
    assert(radio_cover_stream_image("http://example.com/a.jpeg"));
    // TLS is not spent on it, and a page is not a picture.
    assert(!radio_cover_stream_image("https://img.radioparadise.com/covers/l/9815.jpg"));
    assert(!radio_cover_stream_image("http://radio.example.com/"));
    assert(!radio_cover_stream_image("@"));
    assert(!radio_cover_stream_image(""));
}

static void test_a_heard_song_s_picture_and_length(void)
{
    char path[64];
    assert(radio_cover_heard_lookup_path("1563272025", path, sizeof(path)) > 0U);
    assert(strcmp(path, "/lookup?id=1563272025") == 0);
    assert(radio_cover_heard_lookup_path("15632x", path, sizeof(path)) == 0U);
    assert(radio_cover_heard_lookup_path("", path, sizeof(path)) == 0U);
    // Евгений Мартынов, «Лебединая верность»: 293 s long.
    size_t lookup_length = 0U;
    char *lookup = read_fixture("tests/fixtures/itunes_lookup_martynov.json", &lookup_length);
    uint32_t song_ms = 0U;
    assert(radio_cover_read_length(lookup, lookup_length, &song_ms) && song_ms == 293000U);
    free(lookup);
    assert(!radio_cover_read_length("{\"resultCount\":0,\"results\":[]}", 31U, &song_ms));

    char url[RADIO_COVER_URL_MAX];
    assert(radio_cover_heard_picture("https://is1-ssl.mzstatic.com/image/thumb/Music115/v4/dc/a8/"
                                     "0e/dca80e3c-68bd-d1ed-04c4-cd6956500419/cover.jpg/"
                                     "400x400cc.jpg",
                                     160U, url, sizeof(url)));
    assert(strcmp(url, "http://is1-ssl.mzstatic.com/image/thumb/Music115/v4/dc/a8/0e/"
                       "dca80e3c-68bd-d1ed-04c4-cd6956500419/cover.jpg/160x160bb.jpg") == 0);
    // What the station called it at the time: the same song by either half.
    const char *artist = "Evgeniy Martynov & Sovremennik";
    const char *title = "Лебединая верность";
    radio_cover_query_t query;
    assert(radio_cover_split("МАРТЫНОВ, ЕВГЕНИЙ - ЛЕБЕДИНАЯ ВЕРНОСТЬ", &query));
    assert(radio_cover_resembles(&query, artist, title));
    assert(radio_cover_split("ЛЕПС, ГРИГОРИЙ - ЛЕБЕДИНАЯ ВЕРНОСТЬ", &query));
    assert(radio_cover_resembles(&query, artist, title));
    // The song before, still playing when the next one's title came.
    assert(radio_cover_split("БУЙНОВ, АЛЕКСАНДР - КРАСАВИЦА ЖЕНА", &query));
    assert(!radio_cover_resembles(&query, artist, title));

    assert(!radio_cover_heard_picture("https://example.com/a/400x400cc.jpg", 160U, url, sizeof(url)));
    assert(!radio_cover_heard_picture("http://is1-ssl.mzstatic.com/a/400x400cc.jpg", 160U, url,
                                      sizeof(url)));
    assert(!radio_cover_heard_picture("https://is1-ssl.mzstatic.com/a b/400x400cc.jpg", 160U, url,
                                      sizeof(url)));
}

static void test_the_tuner_s_line_waits_for_another_song(void)
{
    char line[96] = "";
    assert(!radio_cover_tuner_line(line, sizeof(line), "Europa Plus 106.2"));
    assert(line[0] == '\0');
    assert(radio_cover_tuner_line(line, sizeof(line), "Anotr - Talk To You ** www.europaplus"));
    // Whole at last, a piece later: the same song.
    assert(!radio_cover_tuner_line(line, sizeof(line), "Anotr - Talk To You ** www.europaplus.ru"));
    assert(strcmp(line, "Anotr - Talk To You ** www.europaplus") == 0);
    assert(!radio_cover_tuner_line(line, sizeof(line), "Anotr - Talk To You"));
    // A slogan between titles leaves the song up.
    assert(!radio_cover_tuner_line(line, sizeof(line), "Call us 8 800 555"));
    assert(!radio_cover_tuner_line(line, sizeof(line), ""));
    assert(radio_cover_tuner_line(line, sizeof(line), "Moby - Porcelain"));
    assert(strcmp(line, "Moby - Porcelain") == 0);
    assert(!radio_cover_tuner_line(NULL, 0U, "Moby - Porcelain"));
}

int main(void)
{
    test_the_line_is_split_and_its_brackets_left_out();
    test_the_search_is_encoded();
    test_only_the_song_itself_is_taken();
    test_a_near_miss_finds_nothing();
    test_a_station_s_own_picture();
    test_deezer_s_own_answers();
    test_itunes_as_the_second_catalogue();
    test_matching_another_catalogue_s_answer();
    test_a_heard_song_s_picture_and_length();
    test_the_tuner_s_line_waits_for_another_song();
    puts("radio_cover tests passed");
    return 0;
}
