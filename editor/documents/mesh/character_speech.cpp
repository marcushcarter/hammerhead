#include <editor/documents/mesh/character_speech.h>
#include <algorithm>
#include <iterator>
#include <span>

namespace hh {

struct SpellingSound { std::string_view spelling; std::string_view sounds; };

static constexpr SpellingSound IRREGULAR_WORDS[] = {
    { "the", "TA" }, { "sure", "CUR" }, { "heard", "KRD" }, { "minutes", "PIDIDS" }, { "a", "A" }, { "i", "AI" }, { "im", "AIP" }, { "ive", "AIF" }, { "id", "AID" },
    { "ill", "AID" }, { "you", "IU" }, { "your", "IOR" }, { "youre", "IOR" }, { "to", "DU" }, { "do", "DU" },
    { "of", "AF" }, { "was", "UAS" }, { "what", "UAD" }, { "whats", "UADS" }, { "who", "KU" }, { "know", "DOU" },
    { "said", "SED" }, { "have", "KEF" }, { "are", "AR" }, { "were", "UR" }, { "they", "TEI" }, { "there", "TER" },
    { "their", "TER" }, { "theyre", "TER" }, { "where", "UER" }, { "here", "KIR" }, { "some", "SAP" }, { "something", "SAPTIK" },
    { "someone", "SAPUAD" }, { "come", "KAP" }, { "done", "DAD" }, { "one", "UAD" }, { "love", "DAF" }, { "give", "KIF" },
    { "every", "EFRI" }, { "everything", "EFRITIK" }, { "any", "EDI" }, { "anymore", "EDIPOR" }, { "would", "UUD" }, { "could", "KUD" },
    { "should", "CUD" }, { "friend", "FRED" }, { "people", "PIPAD" }, { "because", "PIKOS" }, { "beautiful", "PIUDIFAD" }, { "really", "RIDI" },
    { "actually", "EKCUADI" }, { "idea", "AIDIA" }, { "about", "APAUD" }, { "again", "AKED" }, { "think", "TIK" }, { "this", "TIS" },
    { "is", "IS" }, { "thought", "TOD" }, { "laugh", "DEF" }, { "enough", "IDAF" }, { "touched", "DACD" }, { "called", "KODD" },
    { "call", "KOD" }, { "always", "ODUEIS" }, { "minute", "PIDID" }, { "chocolate", "COKDID" }, { "wait", "UEID" }, { "believe", "PIDIF" },
    { "remember", "RIPEPR" }, { "tomorrow", "DAPOROU" }, { "coffee", "KOFI" }, { "favorite", "FEIFRID" }, { "only", "OUDI" }, { "dont", "DOUD" },
    { "wont", "UOUD" }, { "cant", "KEDD" }, { "goodbye", "KUDPAI" }, { "oh", "OU" }, { "mmm", "P" }, { "ugh", "AK" },
    { "wow", "UAU" }, { "hello", "KEDOU" }, { "great", "KREID" }, { "old", "OUD" }, { "told", "DOUD" }, { "both", "POUT" },
    { "watch", "UOC" }, { "talk", "DOK" }, { "walk", "UOK" },
};

static constexpr SpellingSound LETTER_GROUPS[] = {
    { "igh", "AI" }, { "tch", "C" }, { "sh", "C" }, { "ch", "C" }, { "th", "T" }, { "ph", "F" }, { "wh", "U" }, { "ck", "K" },
    { "qu", "KU" }, { "ng", "K" }, { "ee", "I" }, { "ea", "I" }, { "oo", "U" }, { "ou", "AU" }, { "ow", "AU" }, { "oa", "OU" },
    { "ai", "EI" }, { "ay", "EI" }, { "ey", "I" }, { "oi", "OI" }, { "oy", "OI" }, { "au", "O" }, { "aw", "O" }, { "ew", "U" },
    { "ue", "U" }, { "er", "R" }, { "ir", "R" }, { "ur", "R" }, { "ar", "AR" }, { "or", "OR" }, { "kn", "D" }, { "wr", "R" },
    { "gh", "" },
};

static constexpr std::string_view OPEN_QUESTIONS[] = { "who", "what", "whats", "where", "when", "why", "how", "which" };

static constexpr std::string_view SMALL_WORDS[] = {
    "the", "a", "an", "to", "of", "is", "it", "its", "i", "im", "ive", "ill", "id", "you", "your", "youre", "he", "she", "we", "they", "me", "my", "us", "him", "her", "them",
    "and", "or", "but", "so", "that", "thats", "this", "was", "were", "are", "be", "been", "am", "do", "did", "does", "have", "has", "had", "in", "on", "at", "for", "from",
    "with", "as", "if", "there", "here", "what", "whats", "who", "where", "when", "why", "how", "can", "could", "would", "should", "will", "just", "let", "very", "going", "oh", "ugh", "hmm", "mmm",
};
static constexpr float SHOUT_STRESS = 1.5f;
static constexpr float MINOR_STRESS = 0.6f;

static bool _letter_of(char p_char)
{
    return (p_char >= 'a' && p_char <= 'z') || (p_char >= 'A' && p_char <= 'Z');
}

static bool _vowel(char p_letter)
{
    return std::string_view("aeiou").find(p_letter) != std::string_view::npos;
}

static std::string_view _long_vowel(char p_letter)
{
    switch (p_letter) {
        case 'a': return "EI";
        case 'e': return "I";
        case 'i': return "AI";
        case 'o': return "OU";
        default: return "U";
    }
}

static std::string_view _letter(std::string_view p_word, size_t p_at)
{
    const char c = p_word[p_at];
    const size_t left = p_word.size() - p_at;
    const bool only_vowel = std::count_if(p_word.begin(), p_word.end(), _vowel) == 1;
    if (_vowel(c)) {
        if (left == 1 && c == 'e' && !only_vowel) return "";
        if (left == 1 && (c == 'o' || only_vowel)) return _long_vowel(c);
        if (left == 3 && p_word.back() == 'e' && !_vowel(p_word[p_at + 1])) return _long_vowel(c);
    }
    switch (c) {
        case 'b': case 'p': case 'm': return "P";
        case 'f': case 'v': return "F";
        case 't': case 'd': case 'n': case 'l': return "D";
        case 'c': return left > 1 && std::string_view("eiy").find(p_word[p_at + 1]) != std::string_view::npos ? "S" : "K";
        case 'k': case 'g': case 'h': case 'q': return "K";
        case 'j': return "C";
        case 's': case 'z': return "S";
        case 'x': return "KS";
        case 'r': return "R";
        case 'w': return "U";
        case 'y': return left == 1 && p_word.size() <= 3 ? "AI" : "I";
        case 'a': case 'e': return "E";
        case 'i': return "I";
        case 'o': case 'u': return "A";
        default: return "";
    }
}

static std::string _word_sounds(std::string_view p_word)
{
    const auto irregular = std::find_if(std::begin(IRREGULAR_WORDS), std::end(IRREGULAR_WORDS), [&](const SpellingSound& e) { return e.spelling == p_word; });
    if (irregular != std::end(IRREGULAR_WORDS)) return std::string(irregular->sounds);
    std::string out;
    for (size_t i = 0; i < p_word.size();) {
        const auto group = std::find_if(std::begin(LETTER_GROUPS), std::end(LETTER_GROUPS), [&](const SpellingSound& e) { return p_word.substr(i).starts_with(e.spelling); });
        const bool grouped = group != std::end(LETTER_GROUPS);
        for (const char s : grouped ? group->sounds : _letter(p_word, i)) if (out.empty() || out.back() != s) out += s;
        i += grouped ? group->spelling.size() : 1;
    }
    return out;
}

static bool _contains(std::span<const std::string_view> p_words, std::string_view p_word)
{
    return std::find(p_words.begin(), p_words.end(), p_word) != p_words.end();
}

static bool _open_question(std::span<const SpeechWord> p_words)
{
    for (size_t i = 0; i < p_words.size(); ++i) {
        const bool opens = i < 2 || p_words[i - 1].pause;
        if (opens && _contains(OPEN_QUESTIONS, p_words[i].text)) return true;
    }
    return false;
}

static void _finish_sentence(std::span<SpeechWord> r_words, std::string_view p_marks)
{
    if (r_words.empty()) return;
    SentenceMood mood = SentenceMood::STATEMENT;
    if (p_marks.find('?') != std::string_view::npos) mood = _open_question(r_words) ? SentenceMood::ASK_OPEN : SentenceMood::ASK;
    else if (p_marks.find('!') != std::string_view::npos) mood = SentenceMood::EXCLAIM;
    else if (p_marks.starts_with("..")) mood = SentenceMood::TRAIL;

    const size_t count = r_words.size();
    size_t last = count;
    bool shouted = false;
    for (size_t i = 0; i < count; ++i) {
        SpeechWord& w = r_words[i];
        w.mood = mood;
        w.words_left = (uint32_t)(count - 1 - i);
        shouted |= w.shouted;
        if (!_contains(SMALL_WORDS, w.text)) last = i;
    }
    if (shouted) {
        for (SpeechWord& w : r_words) if (w.shouted) w.stress = SHOUT_STRESS;
        return;
    }
    if (last == count) {
        r_words.back().stress = MINOR_STRESS;
        return;
    }
    r_words[last].stress = 1.0f;
    if (count < 5) return;
    size_t second = count;
    for (size_t i = 0; i + 1 < last; ++i) {
        if (_contains(SMALL_WORDS, r_words[i].text)) continue;
        if (second == count || r_words[i].text.size() > r_words[second].text.size()) second = i;
    }
    if (second != count) r_words[second].stress = MINOR_STRESS;
}

std::vector<SpeechWord> speech_words(std::string_view p_text)
{
    std::vector<SpeechWord> out;
    size_t sentence = 0;
    for (size_t i = 0; i < p_text.size();) {
        std::string word;
        uint32_t capitals = 0;
        for (; i < p_text.size(); ++i) {
            const char c = p_text[i];
            const bool capital = c >= 'A' && c <= 'Z';
            if (capital) word += (char)(c - 'A' + 'a');
            else if (c >= 'a' && c <= 'z') word += c;
            else if (c != '\'') break;
            capitals += capital;
        }
        if (std::string sounds = _word_sounds(word); !sounds.empty()) {
            SpeechWord w;
            w.sounds = std::move(sounds);
            w.shouted = word.size() > 1 && capitals == word.size();
            w.text = std::move(word);
            out.push_back(std::move(w));
        }
        const size_t from = i;
        while (i < p_text.size() && std::string_view(",;:.?!").find(p_text[i]) != std::string_view::npos) ++i;
        const std::string_view marks = p_text.substr(from, i - from);
        if (marks.find_first_of(".?!") != std::string_view::npos) {
            _finish_sentence(std::span(out).subspan(sentence), marks);
            sentence = out.size();
        } else if (!marks.empty() && !out.empty()) {
            out.back().pause = true;
        }
        if (marks.empty() && i < p_text.size() && p_text[i] != '\'' && !_letter_of(p_text[i])) ++i;
    }
    _finish_sentence(std::span(out).subspan(sentence), {});
    return out;
}

}
