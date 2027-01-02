#include "adapters/plugins/ComponentResolverPlugin/LeftOut.h"

#include "adapters/plugins/ComponentResolverPlugin/PartPlaces.h"

#include <algorithm>
#include <regex>
#include <vector>

using domain::v1::ComponentFile;
using domain::v1::ComponentPart;

namespace {

    using namespace resolver;

    constexpr double k_mostOfFile = 0.5;       // of its volume, more is not only a carriage
    constexpr double k_blockAssembly = 1.6;    // times the block, for its seals and end caps
    constexpr double k_leastRail = 60.0;       // mm
    constexpr double k_sameVersion = 0.6;      // of the largest of the two

    class Leaver
    {
    public:
        Leaver(const Component& component, const Joint& joint) : m_component(component), m_file(component.file), m_joint(joint)
        {
            for (int i = 0; i < static_cast<int>(m_file.parts.size()); ++i)
                if (m_file.parts[i].shape >= 0 && !isFastener(m_file.parts[i].name)) m_solids.push_back(i);
        }

        std::set<int> parts()
        {
            leaveRail();
            if (m_joint.isOnHolder) leaveCarriage();
            // Of a toolhead every version is shown, because the others can fit too.
            if (!m_component.isToolhead) leaveVersions();
            if (m_joint.replaced >= 0) m_left.insert(m_joint.replaced);
            leaveScrews();
            return m_left;
        }

    private:
        std::vector<int> solidsIn(int assembly) const
        {
            std::vector<int> solids;
            for (const int i : m_solids)
                if (isIn(m_file, i, assembly)) solids.push_back(i);
            return solids;
        }

        double volumeOf(const std::vector<int>& parts) const
        {
            double volume = 0.0;
            for (const int part : parts) volume += m_file.shapes[m_file.parts[part].shape].volume;
            return volume;
        }

        bool isUsed(int part) const { return (part == m_joint.part && part != m_joint.replaced) || part == m_joint.used; }

        // Not if something that the file is joined with is in there, or a hot end.
        bool canLeave(int assembly, const std::vector<int>& solids) const
        {
            static const std::regex toolhead("nozzle|hot[ _-]?end|heat[ _-]?(block|break|sink)|extruder|stepper|36sth", std::regex::icase);
            if (m_file.parts[assembly].parent < 0 || volumeOf(solids) > k_mostOfFile * volumeOf(m_solids)) return false;
            return std::none_of(solids.begin(), solids.end(), [&](int part)
                {
                    if (isUsed(part)) return true;
                    for (int i = part; i >= 0 && i != assembly; i = m_file.parts[i].parent)
                        if (std::regex_search(m_file.parts[i].name, toolhead)) return true;
                    return false;
                });
        }

        // The printer has the rail, the beam and the block already.
        void leaveRail()
        {
            for (const RailBlock& block : m_component.connectors.blocks)
            {
                m_left.insert(block.part);
                const int assembly = m_file.parts[block.part].parent;
                if (assembly < 0) continue;
                const std::vector<int> solids = solidsIn(assembly);
                Box box;
                for (const int part : solids) box.add(boxOf(m_file, m_file.parts[part]));
                if (box.volume() < k_blockAssembly * boxOf(m_file, m_file.parts[block.part]).volume()) m_left.insert(solids.begin(), solids.end());
            }
            static const std::regex words("mgn|rail|20 ?x? ?20|extrusion|hfsb", std::regex::icase);
            for (const int i : m_solids)
            {
                const ComponentPart& part = m_file.parts[i];
                if (isUsed(i) || (!std::regex_search(part.name, words) && (part.parent < 0 || !std::regex_search(m_file.parts[part.parent].name, words)))) continue;
                glm::dvec3 size = boxOf(m_file, part).size();
                std::sort(&size.x, &size.x + 3);
                if (size.z >= k_leastRail && size.y < 25.0 && size.z > 3.0 * size.y) m_left.insert(i);
            }
        }

        // With a toolchanger in between, a toolhead doesn't need what it has for a rail
        // of its own. Its belts would be next to those of the printer.
        void leaveCarriage()
        {
            static const std::regex belts("\\bbelts?\\b", std::regex::icase);
            for (const RailMount& mount : m_component.connectors.mounts)
            {
                const int part = mount.side.part, assembly = m_file.parts[part].parent;
                if (isUsed(part) || isBoughtPart(m_file.parts[part].name)) continue;
                const std::vector<int> solids = assembly >= 0 ? solidsIn(assembly) : std::vector<int>();
                if (assembly >= 0 && canLeave(assembly, solids)) m_left.insert(solids.begin(), solids.end());
            }
            for (const int i : m_solids)
            {
                if (isUsed(i)) continue;
                for (int part = i; part >= 0 && m_file.parts[part].parent >= 0; part = m_file.parts[part].parent)
                    if (std::regex_search(m_file.parts[part].name, belts)) m_left.insert(i);
            }
        }

        // Parts next to each other in the same assembly and in the same place, such as the
        // belt clamps for 6 and 9 mm belts. The first one stays.
        void leaveVersions()
        {
            std::vector<int> order(m_solids);
            std::stable_partition(order.begin(), order.end(), [&](int part) { return isUsed(part); });
            std::vector<int> kept;
            for (const int part : order)
            {
                if (m_left.count(part)) continue;
                const Box box = boxOf(m_file, m_file.parts[part]);
                const bool isVersion = !isUsed(part) && std::any_of(kept.begin(), kept.end(), [&](int other)
                    {
                        if (m_file.parts[other].parent != m_file.parts[part].parent) return false;
                        const Box known = boxOf(m_file, m_file.parts[other]);
                        return commonVolume(box, known) > k_sameVersion * std::max(box.volume(), known.volume());
                    });
                if (isVersion) m_left.insert(part);
                else kept.push_back(part);
            }
        }

        // Those in an assembly of which nothing else is left.
        void leaveScrews()
        {
            std::set<int> withSolids, withShown;   // assemblies
            for (const int solid : m_solids)
                for (int i = m_file.parts[solid].parent; i >= 0; i = m_file.parts[i].parent)
                {
                    withSolids.insert(i);
                    if (!m_left.count(solid)) withShown.insert(i);
                }
            for (int part = 0; part < static_cast<int>(m_file.parts.size()); ++part)
                for (int i = m_file.parts[part].parent; i >= 0 && m_file.parts[part].shape >= 0; i = m_file.parts[i].parent)
                    if (withSolids.count(i) && !withShown.count(i)) m_left.insert(part);
        }

        const Component& m_component;
        const ComponentFile& m_file;
        const Joint& m_joint;
        std::vector<int> m_solids;   // all parts but screws and the like
        std::set<int> m_left;
    };

}

std::set<int> resolver::partsToLeaveOut(const Component& component, const Joint& joint)
{
    return Leaver(component, joint).parts();
}
