#include "adapters/loaders/GcodeToolpathLoader.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <unordered_map>

namespace adapters::loaders {

    namespace {

        using domain::v1::ToolpathMoveType;

        // How far a line may be from the arc it stands for, in mm.
        constexpr double k_arcTolerance = 0.005;

        ToolpathMoveType moveType(const std::string& name)
        {
            static const std::unordered_map<std::string, ToolpathMoveType> types = {
                { "External perimeter", ToolpathMoveType::OuterWall },
                { "Perimeter", ToolpathMoveType::InnerWall },
                { "Overhang perimeter", ToolpathMoveType::Perimeter },
                { "Internal infill", ToolpathMoveType::Infill },
                { "Solid infill", ToolpathMoveType::Skin },
                { "Top solid infill", ToolpathMoveType::TopSkin },
                { "Bridge infill", ToolpathMoveType::Bridge },
                { "Ironing", ToolpathMoveType::Ironing },
                { "Gap fill", ToolpathMoveType::GapFill },
                { "Support material", ToolpathMoveType::Support },
                { "Support material interface", ToolpathMoveType::SupportInterface },
                { "Wipe tower", ToolpathMoveType::WipeTower },
                { "Skirt/Brim", ToolpathMoveType::Skirt },
                { "Skirt", ToolpathMoveType::Skirt },
            };
            const auto found = types.find(name);
            return found == types.end() ? ToolpathMoveType::Unknown : found->second;
        }

        // The rest of the line if it starts with the prefix.
        std::optional<std::string> after(const std::string& line, const char* prefix)
        {
            const size_t length = std::char_traits<char>::length(prefix);
            if (line.compare(0, length, prefix) != 0) return std::nullopt;
            return line.substr(length);
        }

        struct Words
        {
            char letter = 0;     // of the command, G or M
            int number = -1;
            std::optional<float> x, y, z, e, f, i, j, r;
        };

        Words parseCommand(const std::string& line)
        {
            Words words;
            const char* at = line.c_str();
            while (*at && *at != ';')
            {
                const char letter = static_cast<char>(std::toupper(static_cast<unsigned char>(*at++)));
                if (letter < 'A' || letter > 'Z') continue;
                char* end = nullptr;
                const float value = std::strtof(at, &end);
                if (end == at) continue;
                at = end;

                if (!words.letter)
                {
                    words.letter = letter;
                    words.number = static_cast<int>(value);
                    if (letter != 'G') break;   // only G commands have words that matter here
                    continue;
                }
                switch (letter)
                {
                case 'X': words.x = value; break;
                case 'Y': words.y = value; break;
                case 'Z': words.z = value; break;
                case 'E': words.e = value; break;
                case 'F': words.f = value; break;
                case 'I': words.i = value; break;
                case 'J': words.j = value; break;
                case 'R': words.r = value; break;
                default: break;
                }
            }
            return words;
        }

        class Reader
        {
        public:
            void readLine(const std::string& line)
            {
                if (line.empty()) return;
                if (line[0] == ';') readComment(line);
                else runCommand(parseCommand(line));
            }

            GcodeToolpath take()
            {
                auto& layers = m_result.toolpath.layers;
                if (layers.empty())
                    throw std::runtime_error("it has no ;LAYER_CHANGE comments, only G-code from PrusaSlicer can be read");

                bool first = true;
                auto& bounds = m_result.toolpath.bounds;
                for (const auto& layer : layers)
                {
                    for (const auto& segment : layer.segments)
                    {
                        if (!segment.isExtruding()) continue;
                        for (const glm::vec3& point : { segment.start.position, segment.end.position })
                        {
                            bounds.min = first ? point : glm::min(bounds.min, point);
                            bounds.max = first ? point : glm::max(bounds.max, point);
                            first = false;
                        }
                    }
                }
                if (first) throw std::runtime_error("nothing in it is extruded");
                return std::move(m_result);
            }

        private:
            void readComment(const std::string& line)
            {
                if (line == ";LAYER_CHANGE")
                {
                    m_result.toolpath.layers.emplace_back();
                    m_result.toolpath.layers.back().z = m_position.z;
                }
                else if (const auto z = after(line, ";Z:"))
                {
                    if (!m_result.toolpath.layers.empty()) m_result.toolpath.layers.back().z = std::strtof(z->c_str(), nullptr);
                }
                else if (const auto type = after(line, ";TYPE:"))
                {
                    m_custom = *type == "Custom";
                    m_type = moveType(*type);
                }
                else if (const auto width = after(line, ";WIDTH:")) m_width = std::strtof(width->c_str(), nullptr);
                else if (const auto generator = after(line, "; generated by "))
                    m_result.generator = generator->substr(0, generator->find(" on "));
                else if (const auto time = after(line, "; estimated printing time (normal mode) = "))
                    m_result.printTime = *time;
                else if (const auto filament = after(line, "; filament used [mm] = "))
                    m_result.filament = *filament + " mm";
            }

            void runCommand(const Words& words)
            {
                if (words.letter == 'M')
                {
                    if (words.number == 82) m_relativeE = false;
                    else if (words.number == 83) m_relativeE = true;
                    return;
                }
                if (words.letter != 'G') return;

                switch (words.number)
                {
                case 0:
                case 1: move(words); break;
                case 2:
                case 3: arc(words, words.number == 2); break;
                case 90: m_relative = false; break;
                case 91: m_relative = true; break;
                case 92:
                    if (words.x) m_position.x = *words.x;
                    if (words.y) m_position.y = *words.y;
                    if (words.z) m_position.z = *words.z;
                    if (words.e) m_e = *words.e;
                    break;
                default: break;
                }
            }

            glm::vec3 target(const Words& words) const
            {
                glm::vec3 to = m_position;
                if (words.x) to.x = m_relative ? to.x + *words.x : *words.x;
                if (words.y) to.y = m_relative ? to.y + *words.y : *words.y;
                if (words.z) to.z = m_relative ? to.z + *words.z : *words.z;
                return to;
            }

            // The filament that the command pushes, less than 0 if it pulls back.
            float extrusion(const Words& words)
            {
                if (!words.e) return 0.0f;
                if (m_relativeE) return *words.e;
                const float delta = *words.e - m_e;
                m_e = *words.e;
                return delta;
            }

            void move(const Words& words)
            {
                if (words.f) m_feedRate = *words.f / 60.0f;
                const float pushed = extrusion(words);
                lineTo(target(words), pushed);
            }

            void arc(const Words& words, bool clockwise)
            {
                if (words.r || (!words.i && !words.j))
                    throw std::runtime_error("it has an arc without a center, which can't be read");
                if (words.f) m_feedRate = *words.f / 60.0f;
                const float pushed = extrusion(words);

                constexpr double pi = 3.14159265358979323846;
                const glm::dvec3 from(m_position);
                const glm::dvec3 to(target(words));
                const glm::dvec2 center(from.x + words.i.value_or(0.0f), from.y + words.j.value_or(0.0f));
                const double radius = std::hypot(from.x - center.x, from.y - center.y);
                const double begin = std::atan2(from.y - center.y, from.x - center.x);
                double turn = std::atan2(to.y - center.y, to.x - center.x) - begin;
                if (clockwise && turn >= 0.0) turn -= 2.0 * pi;
                if (!clockwise && turn <= 0.0) turn += 2.0 * pi;

                const double step = radius > k_arcTolerance ? 2.0 * std::acos(1.0 - k_arcTolerance / radius) : pi;
                const int lines = (std::max)(1, static_cast<int>(std::ceil(std::abs(turn) / step)));
                for (int line = 1; line < lines; ++line)
                {
                    const double part = static_cast<double>(line) / lines;
                    const double angle = begin + turn * part;
                    lineTo(glm::vec3(center.x + radius * std::cos(angle), center.y + radius * std::sin(angle),
                        from.z + (to.z - from.z) * part), pushed / lines);
                }
                lineTo(glm::vec3(to), pushed / lines);
            }

            void lineTo(const glm::vec3& to, float pushed)
            {
                const glm::vec3 from = m_position;
                m_position = to;
                auto& layers = m_result.toolpath.layers;
                if (layers.empty() || m_custom || from == to) return;

                domain::v1::ToolpathSegment segment;
                segment.start = { from, m_feedRate };
                segment.end = { to, m_feedRate };
                // A move that pulls filament back is a wipe.
                const bool extrudes = pushed > 0.0f;
                segment.extrusionDelta = extrudes ? pushed : 0.0f;
                segment.extrusionWidth = extrudes ? m_width : 0.0f;
                segment.moveType = extrudes ? m_type : ToolpathMoveType::Travel;
                layers.back().segments.push_back(segment);
            }

            GcodeToolpath m_result;
            glm::vec3 m_position{ 0.0f };
            float m_e = 0.0f;
            float m_feedRate = 0.0f;   // mm/s
            float m_width = 0.0f;
            ToolpathMoveType m_type = ToolpathMoveType::Unknown;
            bool m_custom = false;     // in the printer's own G-code
            bool m_relative = false;
            bool m_relativeE = false;
        };

    }

    GcodeToolpath loadGcodeToolpath(const std::filesystem::path& file)
    {
        const std::string name = file.u8string();
        std::ifstream in(file, std::ios::binary);
        if (!in) throw std::runtime_error("could not open " + name);

        try
        {
            Reader reader;
            std::string line;
            bool first = true;
            while (std::getline(in, line))
            {
                if (first && line.compare(0, 4, "GCDE") == 0)
                    throw std::runtime_error("it is binary G-code, only text can be read");
                first = false;
                if (!line.empty() && line.back() == '\r') line.pop_back();
                reader.readLine(line);
            }
            if (in.bad()) throw std::runtime_error("it could not be read to the end");
            return reader.take();
        }
        catch (const std::exception& e)
        {
            throw std::runtime_error("could not read " + name + ": " + e.what());
        }
    }

} // namespace adapters::loaders
