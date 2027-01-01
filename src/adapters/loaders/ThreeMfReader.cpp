#include "adapters/loaders/ThreeMfReader.h"

#include <expat.h>
#include <miniz.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

using domain::v1::Mesh;
using domain::v1::VertexColor;

namespace {

    // The same limit as for STEP files: about 0.4 GB in memory.
    constexpr size_t k_mostTriangles = 5'000'000;
    constexpr size_t k_mostVertices = k_mostTriangles * 3;

    // Components in components. Real files have one or two levels.
    constexpr int k_deepestNesting = 64;

    constexpr char k_namespaceSeparator = '|';

#define THREE_MF_SCHEMA "http://schemas.microsoft.com/3dmanufacturing/"
    constexpr const char* k_schema = THREE_MF_SCHEMA;
    constexpr const char* k_core = THREE_MF_SCHEMA "core/2015/02";
    constexpr const char* k_materials = THREE_MF_SCHEMA "material/2015/02";
    constexpr const char* k_production = THREE_MF_SCHEMA "production/2015/06";
    constexpr const char* k_productionPath = THREE_MF_SCHEMA "production/2015/06|path";
    constexpr const char* k_triangleSets = THREE_MF_SCHEMA "trianglesets/2021/07";
#undef THREE_MF_SCHEMA

    // The text is for the user.
    [[noreturn]] void fail(const std::string& problem) { throw std::runtime_error(problem); }
    [[noreturn]] void failDamaged() { fail("this is not a 3MF file, or it is damaged"); }
    [[noreturn]] void failTooBig() { fail("it is too big, with more than 5 million triangles"); }

    // ---- The archive ----

    class Archive
    {
    public:
        explicit Archive(const std::string& path)
        {
            // miniz takes UTF-8.
            if (!mz_zip_reader_init_file(&m_zip, std::filesystem::path(path).u8string().c_str(), 0)) failDamaged();
        }
        ~Archive() { mz_zip_reader_end(&m_zip); }

        Archive(const Archive&) = delete;
        Archive& operator=(const Archive&) = delete;

        bool has(const std::string& name) { return indexOf(name) >= 0; }

        // Calls receive(data, size) until the end of the file or until it returns
        // false. False if the file is missing, damaged or was stopped.
        template <typename Receive>
        bool extract(const std::string& name, Receive& receive)
        {
            const int index = indexOf(name);
            if (index < 0) return false;
            const auto pass = [](void* target, mz_uint64, const void* data, size_t size) -> size_t
                {
                    return (*static_cast<Receive*>(target))(static_cast<const char*>(data), size) ? size : 0;
                };
            return mz_zip_reader_extract_to_callback(&m_zip, static_cast<mz_uint>(index), pass, &receive, 0);
        }

    private:
        int indexOf(const std::string& name)
        {
            // Names in the XML start with a slash, those in the archive don't.
            return mz_zip_reader_locate_file(&m_zip, name.c_str() + (name.rfind('/', 0) == 0 ? 1 : 0), nullptr, 0);
        }

        mz_zip_archive m_zip{};
    };

    // ---- XML ----

    class Attributes
    {
    public:
        explicit Attributes(const XML_Char** pairs) : m_pairs(pairs) {}

        // Null if it is not there.
        const char* find(const char* name) const
        {
            for (const XML_Char** pair = m_pairs; *pair; pair += 2)
                if (std::strcmp(*pair, name) == 0) return pair[1];
            return nullptr;
        }

        std::string text(const char* name) const
        {
            const char* value = find(name);
            return value ? value : "";
        }

        double number(const char* name) const
        {
            const char* value = find(name);
            if (!value) failDamaged();
            return takeNumber(value);
        }

        std::optional<uint32_t> index(const char* name) const
        {
            const char* value = find(name);
            if (!value) return std::nullopt;
            uint32_t result = 0;
            if (std::from_chars(value, value + std::strlen(value), result).ec != std::errc()) failDamaged();
            return result;
        }

        uint32_t requiredIndex(const char* name) const
        {
            const auto value = index(name);
            if (!value) failDamaged();
            return *value;
        }

        // Moves past the number. Always with a point, whatever the system language is.
        static double takeNumber(const char*& text)
        {
            while (std::strchr(" \t\r\n+", *text) && *text) ++text;
            double result = 0.0;
            const auto [end, error] = std::from_chars(text, text + std::strlen(text), result);
            if (error != std::errc() || !std::isfinite(result)) failDamaged();
            text = end;
            return result;
        }

    private:
        const XML_Char** m_pairs;
    };

    // Reads one XML file in the archive, piece by piece.
    class XmlParser
    {
    public:
        virtual ~XmlParser() = default;

        void parse(Archive& archive, const std::string& name)
        {
            const std::unique_ptr<std::remove_pointer_t<XML_Parser>, decltype(&XML_ParserFree)> parser(
                XML_ParserCreateNS(nullptr, k_namespaceSeparator), &XML_ParserFree);
            if (!parser) throw std::bad_alloc();
            m_parser = parser.get();

            XML_SetUserData(m_parser, this);
            XML_SetElementHandler(m_parser,
                [](void* self, const XML_Char* element, const XML_Char** attributes)
                {
                    static_cast<XmlParser*>(self)->guarded([&](XmlParser& p) { p.begin(element, Attributes(attributes)); });
                },
                [](void* self, const XML_Char* element)
                {
                    static_cast<XmlParser*>(self)->guarded([&](XmlParser& p) { p.end(element); });
                });
            XML_SetStartNamespaceDeclHandler(m_parser, [](void* self, const XML_Char* prefix, const XML_Char* uri)
                {
                    static_cast<XmlParser*>(self)->guarded([&](XmlParser& p)
                        { p.m_namespaces[prefix ? prefix : ""] = uri ? uri : ""; });
                });

            auto receive = [this](const char* data, size_t size)
                {
                    return XML_Parse(m_parser, data, static_cast<int>(size), XML_FALSE) == XML_STATUS_OK;
                };
            const bool complete = archive.extract(name, receive)
                && XML_Parse(m_parser, nullptr, 0, XML_TRUE) == XML_STATUS_OK;
            if (m_error) std::rethrow_exception(m_error);
            if (!complete) failDamaged();
        }

    protected:
        // Names are "namespace|name", or only the name without a namespace. These
        // can throw.
        virtual void begin(const char* element, const Attributes& attributes) = 0;
        virtual void end(const char*) {}

        // Of a prefix. Empty if it is not declared.
        std::string namespaceOf(const std::string& prefix) const
        {
            const auto found = m_namespaces.find(prefix);
            return found == m_namespaces.end() ? "" : found->second;
        }

    private:
        // Exceptions can't pass through expat, which is C. They wait in m_error.
        template <typename Call>
        void guarded(Call call)
        {
            if (m_error) return;
            try
            {
                call(*this);
            }
            catch (...)
            {
                m_error = std::current_exception();
                XML_StopParser(m_parser, XML_FALSE);
            }
        }

        XML_Parser m_parser = nullptr;
        std::exception_ptr m_error;
        std::map<std::string, std::string> m_namespaces;
    };

    // ---- What is in the file ----

    // Objects are numbered per model file in the archive.
    using ObjectId = std::pair<std::string, uint32_t>;

    // Puts an object somewhere, in another object or on the plate.
    struct Placement
    {
        ObjectId object;
        glm::dmat4 transform{ 1.0 };
    };

    struct Object
    {
        std::string name;
        bool isModel = true;   // and not support, or a shape that only changes settings
        std::vector<glm::vec3> vertices;
        std::vector<glm::uvec3> triangles;
        std::vector<VertexColor> colors;   // one for each triangle
        std::vector<Placement> components;
    };

    struct Contents
    {
        std::map<ObjectId, Object> objects;
        std::vector<Placement> plate;
        double millimetres = 1.0;   // in one unit of the file
    };

    // PrusaSlicer puts all volumes of an object in one mesh. This is one of them.
    struct Volume
    {
        uint32_t first = 0;   // triangle
        uint32_t last = 0;    // included
        std::string name;
        bool isModel = true;
    };

    // What slicers store about an object, next to the 3MF standard.
    struct SlicerNotes
    {
        struct Part
        {
            std::string name;
            bool isModel = true;
        };

        std::string name;
        std::vector<Volume> volumes;      // PrusaSlicer
        std::map<uint32_t, Part> parts;   // Bambu Studio and OrcaSlicer, by the number of the component
    };

    // The path of the model in the archive, for example /3D/3dmodel.model.
    class RelationshipsParser final : public XmlParser
    {
    public:
        std::string model;

    private:
        void begin(const char*, const Attributes& attributes) override
        {
            constexpr std::string_view k_kind = "/3dmodel";
            const std::string type = attributes.text("Type");
            if (type.size() > k_kind.size() && type.compare(type.size() - k_kind.size(), k_kind.size(), k_kind) == 0)
                model = attributes.text("Target");
        }
    };

    class ModelParser final : public XmlParser
    {
    public:
        // Only the main model file says what is on the plate.
        ModelParser(Contents& contents, std::string path, bool isMain)
            : m_contents(contents), m_path(std::move(path)), m_isMain(isMain) {}

    private:
        void begin(const char* element, const Attributes& attributes) override
        {
            if (const char* core = nameIn(k_core, element)) beginCore(core, attributes);
            else if (const char* material = nameIn(k_materials, element)) beginMaterial(material, attributes);
        }

        void end(const char* element) override
        {
            const char* name = nameIn(k_core, element);
            if (!name || std::strcmp(name, "object") != 0 || !m_object) return;

            for (const glm::uvec3& triangle : m_object->triangles)
                if (std::max({ triangle.x, triangle.y, triangle.z }) >= m_object->vertices.size()) failDamaged();
            m_object = nullptr;
        }

        // Without the namespace, or null if it is from another one.
        static const char* nameIn(const char* space, const char* element)
        {
            const size_t length = std::strlen(space);
            return std::strncmp(element, space, length) == 0 && element[length] == k_namespaceSeparator
                ? element + length + 1 : nullptr;
        }

        void beginCore(const char* element, const Attributes& attributes)
        {
            const auto is = [element](const char* name) { return std::strcmp(element, name) == 0; };

            if (is("vertex") && m_object)
            {
                if (++m_vertexCount > k_mostVertices) failTooBig();
                m_object->vertices.emplace_back(attributes.number("x"), attributes.number("y"), attributes.number("z"));
            }
            else if (is("triangle") && m_object)
            {
                if (++m_triangleCount > k_mostTriangles) failTooBig();
                m_object->triangles.emplace_back(attributes.requiredIndex("v1"), attributes.requiredIndex("v2"),
                    attributes.requiredIndex("v3"));
                m_object->colors.push_back(colorOf(attributes, "p1"));
            }
            else if (is("object"))
            {
                m_object = &m_contents.objects[{ m_path, attributes.requiredIndex("id") }];
                *m_object = {};
                m_object->name = attributes.text("name");
                const std::string type = attributes.text("type");
                m_object->isModel = type.empty() || type == "model";
                m_objectGroup = attributes.index("pid");
                m_objectColor = {};   // for colorOf(), if there is no index
                m_objectColor = colorOf(attributes, "pindex");
            }
            else if (is("component") && m_object) m_object->components.push_back(placement(attributes));
            else if (is("item") && m_isMain) m_contents.plate.push_back(placement(attributes));
            else if (is("basematerials")) m_group = &m_groups[attributes.requiredIndex("id")];
            else if (is("base") && m_group) m_group->push_back(toColor(attributes.text("displaycolor")));
            else if (is("model")) beginModel(attributes);
        }

        void beginMaterial(const char* element, const Attributes& attributes)
        {
            if (std::strcmp(element, "colorgroup") == 0) m_group = &m_groups[attributes.requiredIndex("id")];
            else if (std::strcmp(element, "color") == 0 && m_group) m_group->push_back(toColor(attributes.text("color")));
        }

        void beginModel(const Attributes& attributes)
        {
            static const std::map<std::string, double> k_units{ { "", 1.0 }, { "millimeter", 1.0 }, { "micron", 0.001 },
                { "centimeter", 10.0 }, { "inch", 25.4 }, { "foot", 304.8 }, { "meter", 1000.0 } };
            const auto unit = k_units.find(attributes.text("unit"));
            if (unit == k_units.end()) failDamaged();
            if (m_isMain) m_contents.millimetres = unit->second;

            // Without these, the file would look different from what was meant.
            const std::string required = attributes.text("requiredextensions");
            for (size_t from = 0; from < required.size();)
            {
                const size_t to = std::min(required.find(' ', from), required.size());
                const std::string prefix = required.substr(from, to - from);
                from = to + 1;
                if (prefix.empty()) continue;
                const std::string space = namespaceOf(prefix);
                if (space != k_production && space != k_materials && space != k_triangleSets)
                    fail("it needs the 3MF extension \"" + extensionName(space.empty() ? prefix : space)
                        + "\", which Pistachio can't read");
            }
        }

        // "beamlattice" for http://schemas.microsoft.com/3dmanufacturing/beamlattice/2017/02.
        static std::string extensionName(const std::string& space)
        {
            const size_t start = std::strlen(k_schema);
            return space.rfind(k_schema, 0) == 0 ? space.substr(start, space.find('/', start) - start) : space;
        }

        Placement placement(const Attributes& attributes) const
        {
            Placement result;
            const char* path = attributes.find(k_productionPath);
            result.object = { path ? path : m_path, attributes.requiredIndex("objectid") };
            if (const char* numbers = attributes.find("transform"))
            {
                // Three numbers for where each axis goes, and then the offset.
                for (int column = 0; column < 4; ++column)
                    for (int row = 0; row < 3; ++row) result.transform[column][row] = Attributes::takeNumber(numbers);
            }
            return result;
        }

        // That of the triangle, or else of the object. The colors of its other two
        // corners are not used.
        VertexColor colorOf(const Attributes& attributes, const char* indexName) const
        {
            const auto index = attributes.index(indexName);
            auto group = attributes.index("pid");
            if (!index) return m_objectColor;
            if (!group) group = m_objectGroup;
            // Textures and mixed materials are not read, so they are not found.
            const auto found = group ? m_groups.find(*group) : m_groups.end();
            return found != m_groups.end() && *index < found->second.size() ? found->second[*index] : VertexColor{};
        }

        // #RRGGBB or #RRGGBBAA.
        static VertexColor toColor(const std::string& text)
        {
            if ((text.size() != 7 && text.size() != 9) || text[0] != '#') return {};
            uint32_t value = 0;
            const auto [end, error] = std::from_chars(text.data() + 1, text.data() + 7, value, 16);
            if (error != std::errc() || end != text.data() + 7) return {};
            return { static_cast<uint8_t>(value >> 16), static_cast<uint8_t>(value >> 8), static_cast<uint8_t>(value), 255 };
        }

        Contents& m_contents;
        std::string m_path;
        bool m_isMain;

        Object* m_object = nullptr;   // the one being read
        std::optional<uint32_t> m_objectGroup;
        VertexColor m_objectColor{};

        std::map<uint32_t, std::vector<VertexColor>> m_groups;
        std::vector<VertexColor>* m_group = nullptr;

        size_t m_vertexCount = 0;
        size_t m_triangleCount = 0;
    };

    // Metadata/Slic3r_PE_model.config of PrusaSlicer and Metadata/model_settings.config
    // of Bambu Studio and OrcaSlicer, which are almost the same.
    class SlicerNotesParser final : public XmlParser
    {
    public:
        explicit SlicerNotesParser(std::map<uint32_t, SlicerNotes>& notes) : m_notes(notes) {}

    private:
        void begin(const char* element, const Attributes& attributes) override
        {
            const auto is = [element](const char* name) { return std::strcmp(element, name) == 0; };
            if (is("object"))
            {
                m_object = &m_notes[attributes.requiredIndex("id")];
                m_name = &m_object->name;
                m_isModel = nullptr;
            }
            else if (!m_object) return;
            else if (is("volume"))
            {
                m_object->volumes.push_back({ attributes.requiredIndex("firstid"), attributes.requiredIndex("lastid"), {}, true });
                m_name = &m_object->volumes.back().name;
                m_isModel = &m_object->volumes.back().isModel;
            }
            else if (is("part"))
            {
                SlicerNotes::Part& part = m_object->parts[attributes.requiredIndex("id")];
                const std::string kind = attributes.text("subtype");
                part.isModel = kind.empty() || kind == "normal_part";
                m_name = &part.name;
                m_isModel = nullptr;
            }
            else if (is("metadata"))
            {
                const std::string key = attributes.text("key");
                if (key == "name") *m_name = attributes.text("value");
                else if (key == "volume_type" && m_isModel) *m_isModel = attributes.text("value") == "ModelPart";
            }
        }

        void end(const char* element) override
        {
            if (std::strcmp(element, "object") == 0) m_object = nullptr;
        }

        std::map<uint32_t, SlicerNotes>& m_notes;
        SlicerNotes* m_object = nullptr;
        std::string* m_name = nullptr;
        bool* m_isModel = nullptr;
    };

    // ---- The mesh ----

    // Fills a mesh with everything on the plate, and with the tree of what is in it.
    class MeshBuilder
    {
    public:
        MeshBuilder(Mesh& mesh, const Contents& contents, const std::map<uint32_t, SlicerNotes>& notes, const std::string& mainPath)
            : m_mesh(mesh), m_contents(contents), m_notes(notes), m_mainPath(mainPath) {}

        // Shapes that are not part of the model, such as modifiers.
        size_t leftOut = 0;

        void build()
        {
            double triangles = 0.0;
            for (const Placement& item : m_contents.plate) triangles += measure(item.object).triangles;
            if (triangles > static_cast<double>(k_mostTriangles)) failTooBig();

            m_mesh.vertices.reserve(static_cast<size_t>(triangles) * 3);
            m_mesh.indices.reserve(static_cast<size_t>(triangles) * 3);
            m_mesh.colors.reserve(static_cast<size_t>(triangles) * 3);
            addAll(m_contents.plate, glm::scale(glm::dmat4(1.0), glm::dvec3(m_contents.millimetres)), nullptr);
        }

    private:
        struct Size
        {
            double triangles = 0.0;   // can be far more than fits in an integer
            int depth = 0;
        };

        // With everything in it. Each object is measured once, so a small file that
        // repeats itself a billion times is found out quickly.
        Size measure(const ObjectId& id, int level = 0)
        {
            if (const auto known = m_sizes.find(id); known != m_sizes.end()) return known->second;

            // Also stops an object that contains itself.
            if (level > k_deepestNesting) failDamaged();
            const Object& object = find(id);
            Size size;
            if (object.isModel)
            {
                size.triangles = static_cast<double>(object.triangles.size());
                for (const Placement& component : object.components)
                {
                    const Size inner = measure(component.object, level + 1);
                    size.triangles += inner.triangles;
                    size.depth = std::max(size.depth, inner.depth + 1);
                }
            }
            if (size.depth > k_deepestNesting) failDamaged();
            return m_sizes[id] = size;
        }

        const Object& find(const ObjectId& id) const
        {
            const auto found = m_contents.objects.find(id);
            if (found == m_contents.objects.end()) failDamaged();
            return found->second;
        }

        // Null if there are none.
        const SlicerNotes* notesOf(const ObjectId& id) const
        {
            const auto found = id.first == m_mainPath ? m_notes.find(id.second) : m_notes.end();
            return found == m_notes.end() ? nullptr : &found->second;
        }

        // Each becomes a nested part, unless there is only one: that is the thing
        // around it. `around` has the notes of that thing, or is null for the plate.
        void addAll(const std::vector<Placement>& placements, const glm::dmat4& transform, const SlicerNotes* around)
        {
            struct Entry
            {
                const Placement* placement;
                std::string name;
            };
            std::vector<Entry> entries;
            for (const Placement& placement : placements)
            {
                const Object& object = find(placement.object);
                const SlicerNotes::Part* part = nullptr;
                if (around)
                    if (const auto found = around->parts.find(placement.object.second); found != around->parts.end())
                        part = &found->second;

                if (!object.isModel || (part && !part->isModel))
                {
                    ++leftOut;
                    continue;
                }
                if (measure(placement.object).triangles == 0.0) continue;

                const SlicerNotes* notes = notesOf(placement.object);
                entries.push_back({ &placement, part && !part->name.empty() ? part->name
                    : notes && !notes->name.empty() ? notes->name : object.name });
            }

            for (const Entry& entry : entries)
            {
                const int part = entries.size() > 1 ? beginPart(entry.name, transform * entry.placement->transform) : -1;
                addObject(entry.placement->object, transform * entry.placement->transform);
                if (part >= 0) endPart(part);
            }
        }

        void addObject(const ObjectId& id, const glm::dmat4& transform)
        {
            const Object& object = find(id);
            const SlicerNotes* notes = notesOf(id);
            if (!object.components.empty()) addAll(object.components, transform, notes);
            if (object.triangles.empty()) return;

            if (!notes || !coversAll(notes->volumes, object.triangles.size()))
            {
                addTriangles(object, 0, object.triangles.size(), transform);
                return;
            }

            const auto isModel = [](const Volume& volume) { return volume.isModel; };
            const auto count = std::count_if(notes->volumes.begin(), notes->volumes.end(), isModel);
            leftOut += notes->volumes.size() - static_cast<size_t>(count);
            for (const Volume& volume : notes->volumes)
            {
                if (!volume.isModel) continue;
                const int part = count > 1 ? beginPart(volume.name, transform) : -1;
                addTriangles(object, volume.first, size_t{ volume.last } + 1, transform);
                if (part >= 0) endPart(part);
            }
        }

        // If not, another program has changed the mesh, and the volumes mean nothing.
        static bool coversAll(const std::vector<Volume>& volumes, size_t triangleCount)
        {
            size_t next = 0;
            for (const Volume& volume : volumes)
            {
                if (volume.first != next || volume.last < volume.first) return false;
                next = size_t{ volume.last } + 1;
            }
            return !volumes.empty() && next == triangleCount;
        }

        void addTriangles(const Object& object, size_t first, size_t end, const glm::dmat4& transform)
        {
            const bool isMirrored = glm::determinant(glm::dmat3(transform)) < 0.0;
            for (size_t i = first; i < end; ++i)
            {
                glm::uvec3 triangle = object.triangles[i];
                if (isMirrored) std::swap(triangle.y, triangle.z);

                glm::vec3 corners[3];
                for (int corner = 0; corner < 3; ++corner)
                    corners[corner] = glm::vec3(transform * glm::dvec4(object.vertices[triangle[corner]], 1.0));

                const glm::vec3 across = glm::cross(corners[1] - corners[0], corners[2] - corners[0]);
                const float length = glm::length(across);
                if (!(length > 0.0f) || !std::isfinite(length)) continue;   // no area

                // Three corners of its own for every triangle, like the other loaders.
                for (const glm::vec3& corner : corners)
                {
                    domain::v1::Vertex vertex;
                    vertex.position = corner;
                    vertex.normal = across / length;
                    m_mesh.indices.push_back(static_cast<uint32_t>(m_mesh.vertices.size()));
                    m_mesh.vertices.push_back(vertex);
                    m_mesh.colors.push_back(object.colors[i]);
                }
            }
        }

        // The transform is from the units of the file.
        int beginPart(const std::string& name, const glm::dmat4& transform)
        {
            const int part = static_cast<int>(m_mesh.parts.size());
            m_mesh.parts.push_back({ name.empty() ? "Part " + std::to_string(part + 1) : name, m_parent, 0,
                glm::scale(transform, glm::dvec3(1.0 / m_contents.millimetres)) });
            m_mesh.partRanges.push_back({ static_cast<uint32_t>(m_mesh.indices.size()), 0 });
            m_parent = part;
            return part;
        }

        void endPart(int part)
        {
            m_mesh.parts[part].nested = static_cast<int>(m_mesh.parts.size()) - part - 1;
            auto& range = m_mesh.partRanges[part];
            range.count = static_cast<uint32_t>(m_mesh.indices.size()) - range.first;
            m_parent = m_mesh.parts[part].parent;

            if (range.count > 0) return;
            m_mesh.parts.resize(part);
            m_mesh.partRanges.resize(part);
        }

        Mesh& m_mesh;
        const Contents& m_contents;
        const std::map<uint32_t, SlicerNotes>& m_notes;
        const std::string& m_mainPath;
        std::map<ObjectId, Size> m_sizes;
        int m_parent = -1;
    };

    // The main model file, and the other ones that it uses.
    std::string readModels(Archive& archive, Contents& contents)
    {
        RelationshipsParser relationships;
        relationships.parse(archive, "_rels/.rels");
        const std::string& mainPath = relationships.model;
        if (mainPath.empty()) failDamaged();
        ModelParser(contents, mainPath, true).parse(archive, mainPath);

        std::vector<std::string> read{ mainPath };
        for (bool foundMore = true; foundMore;)
        {
            std::vector<std::string> needed;
            const auto need = [&](const std::vector<Placement>& placements)
                {
                    for (const Placement& placement : placements)
                    {
                        const std::string& path = placement.object.first;
                        if (std::find(read.begin(), read.end(), path) != read.end()) continue;
                        read.push_back(path);
                        needed.push_back(path);
                    }
                };
            need(contents.plate);
            for (const auto& [id, object] : contents.objects) need(object.components);

            for (const std::string& path : needed) ModelParser(contents, path, false).parse(archive, path);
            foundMore = !needed.empty();
        }
        return mainPath;
    }

    std::shared_ptr<Mesh> readFile(const std::string& path)
    {
        Archive archive(path);
        Contents contents;
        const std::string mainPath = readModels(archive, contents);

        std::map<uint32_t, SlicerNotes> notes;
        for (const char* name : { "Metadata/Slic3r_PE_model.config", "Metadata/model_settings.config" })
            if (archive.has(name)) SlicerNotesParser(notes).parse(archive, name);

        const auto mesh = domain::v1::createMesh({});
        mesh->fileName = std::filesystem::path(path).filename().string();
        mesh->fileLocation = path;

        MeshBuilder builder(*mesh, contents, notes, mainPath);
        builder.build();
        if (mesh->vertices.empty()) fail("there is no solid model in this 3MF file");
        if (std::all_of(mesh->colors.begin(), mesh->colors.end(), [](const VertexColor& color) { return color[3] == 0; }))
            mesh->colors = {};
        domain::v1::measureMesh(*mesh);

        printf("[3MF] %s: %zu triangles, %zu nested parts, %s, %zu shapes left out (modifiers or supports)\n",
            mesh->fileName.c_str(), mesh->indices.size() / 3, mesh->parts.size(),
            mesh->colors.empty() ? "no colors" : "with colors", builder.leftOut);
        return mesh;
    }

}

ports::StepReadResult adapters::read3mf(const std::string& path)
{
    const auto start = std::chrono::steady_clock::now();
    ports::StepReadResult result;
    try
    {
        result.mesh = readFile(path);
    }
    catch (const std::bad_alloc&)
    {
        result.problem = "there is not enough memory to open it";
    }
    catch (const std::exception& error)
    {
        result.problem = error.what();
    }

    const std::chrono::duration<double> seconds = std::chrono::steady_clock::now() - start;
    if (result.mesh)
        printf("[3MF] read %s in %.2f s\n", path.c_str(), seconds.count());
    else
        printf("[3MF] could not read %s: %s\n", path.c_str(), result.problem.c_str());
    return result;
}
