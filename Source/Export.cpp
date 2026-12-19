#include "Export.h"
#include <cmath>

using namespace juce;

namespace RememberExport
{
    String sanitise (const String& s)
    {
        String out;
        for (auto c : s.trim())
        {
            if (CharacterFunctions::isLetterOrDigit (c) || c == '-' || c == '_' || c == '#') out << String::charToString (c);
            else if (c == ' ') out << "-";
        }
        return out;
    }

    String buildStem (const ClipMeta& m)
    {
        StringArray parts;
        auto add = [&] (const String& p) { const auto s = sanitise (p); if (s.isNotEmpty()) parts.add (s); };
        add (m.project);
        add (m.type);
        add (m.form);
        if (m.bpm > 1.0)
        {
            const bool whole = std::abs (m.bpm - std::round (m.bpm)) < 0.05;
            parts.add (whole ? String ((int) std::round (m.bpm)) + "bpm" : String (m.bpm, 1) + "bpm");
        }
        if (m.key.trim().isNotEmpty())
            parts.add (sanitise (m.key) + (m.scale == "Minor" ? "min" : m.scale == "Major" ? "maj" : ""));
        return parts.isEmpty() ? String ("Remember") : parts.joinIntoString ("_");
    }

    String fileName (const String& stem, int take)
    {
        return stem + "_T" + String (take).paddedLeft ('0', takeDigits()) + ".wav";
    }

    int nextTake (const File& folder, const String& stem)
    {
        int best = 0;
        for (const auto& f : folder.findChildFiles (File::findFiles, false, stem + "_T*.wav"))
        {
            const auto n = f.getFileNameWithoutExtension().fromLastOccurrenceOf ("_T", false, false);
            if (n.isNotEmpty() && n.containsOnly ("0123456789")) best = jmax (best, n.getIntValue());
        }
        return best + 1;
    }

    int& bitDepth() { static int b = 24; return b; }
    int& takeDigits() { static int d = 2; return d; }

    File defaultFolder()
    {
        return File::getSpecialLocation (File::userMusicDirectory).getChildFile ("Remember");
    }

    String writeWav (const RememberDSP::Storage& st, int64_t start, int64_t len, double sampleRate, const File& file, float* peakOut)
    {
        float peak = 0.0f;
        if (peakOut != nullptr) *peakOut = 0.0f;
        if (len <= 0) return "Nothing selected";
        if (! file.getParentDirectory().createDirectory()) return "Cannot create folder";

        auto stream = std::make_unique<FileOutputStream> (file);
        if (! stream->openedOk()) return "Cannot write " + file.getFileName();
        stream->setPosition (0);
        stream->truncate();

        WavAudioFormat wav;
        std::unique_ptr<AudioFormatWriter> writer (wav.createWriterFor (stream.get(), sampleRate, (unsigned) st.numCh, (int) bitDepth(), {}, 0));
        if (writer == nullptr) return "Cannot create WAV writer";
        stream.release();   // gehoert jetzt dem Writer

        constexpr int chunk = 1 << 16;
        std::vector<std::vector<float>> buf ((size_t) st.numCh, std::vector<float> (chunk));
        std::vector<float*> ptr;
        for (auto& b : buf) ptr.push_back (b.data());

        for (int64_t done = 0; done < len; done += chunk)
        {
            const int n = (int) std::min<int64_t> (chunk, len - done);
            if (! st.copyRange (start + done, n, ptr.data(), st.numCh))
            {
                writer.reset();
                file.deleteFile();
                return "Selection is no longer in the history";
            }
            for (int c = 0; c < st.numCh; ++c)
                for (int i = 0; i < n; ++i) peak = jmax (peak, std::fabs (buf[(size_t) c][(size_t) i]));
            if (! writer->writeFromFloatArrays (ptr.data(), st.numCh, n))
            {
                writer.reset();
                file.deleteFile();
                return "Write error (disk full?)";
            }
        }
        writer.reset();
        if (peakOut != nullptr) *peakOut = peak;
        return {};
    }

    String writeClipWav (const RememberClip::Clip& clip, const File& file, float* peakOut)
    {
        if (peakOut != nullptr) *peakOut = 0.0f;
        if (clip.empty()) return "The editor is empty";
        if (! file.getParentDirectory().createDirectory()) return "Cannot create folder";

        auto stream = std::make_unique<FileOutputStream> (file);
        if (! stream->openedOk()) return "Cannot write " + file.getFileName();
        stream->setPosition (0);
        stream->truncate();

        WavAudioFormat wav;
        std::unique_ptr<AudioFormatWriter> writer (wav.createWriterFor (stream.get(), clip.sampleRate, (unsigned) clip.numChannels(), (int) bitDepth(), {}, 0));
        if (writer == nullptr) return "Cannot create WAV writer";
        stream.release();

        std::vector<const float*> ptr;
        for (const auto& c : clip.ch) ptr.push_back (c.data());
        float peak = 0.0f;
        for (const auto& c : clip.ch) for (float v : c) peak = jmax (peak, std::fabs (v));
        const bool ok = writer->writeFromFloatArrays (ptr.data(), clip.numChannels(), (int) clip.length());
        writer.reset();
        if (! ok) { file.deleteFile(); return "Write error (disk full?)"; }
        if (peakOut != nullptr) *peakOut = peak;
        return {};
    }

    String clipWarning (float peak)
    {
        if (bitDepth() >= 32 || ! (peak > 1.0f)) return {};
        return "   CLIPPED: peaks +" + String (20.0f * std::log10 (peak), 1) + " dBFS cut at " + String (bitDepth()) + " bit. Use 32 bit float to keep them";
    }
}
