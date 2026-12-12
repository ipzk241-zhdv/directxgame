#include <DX3D/Graphics/Importers/ModelImporter.h>
#include <DX3D/Graphics/Importers/MaterialLoader.h>
#include <DX3D/Graphics/Resources/Texture2D.h>
#include <DX3D/Graphics/Core/GraphicsDevice.h>
#include <DX3D/Graphics/Importers/AssetManager.h>
#include <DX3D/Core/Logger.h>

#include <DirectXMath.h>

#include <charconv>
#include <string_view>
#include <cfloat>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <unordered_map>
#include <vector>
#include <algorithm>

namespace dx3d
{
    using namespace DirectX;

    namespace
    {
        struct VertexKey
        {
            XMFLOAT3 position{};
            XMFLOAT3 normal{};
            XMFLOAT2 texcoord{};

            bool operator==(const VertexKey& other) const noexcept
            {
                return position.x == other.position.x &&
                    position.y == other.position.y &&
                    position.z == other.position.z &&
                    normal.x == other.normal.x &&
                    normal.y == other.normal.y &&
                    normal.z == other.normal.z &&
                    texcoord.x == other.texcoord.x &&
                    texcoord.y == other.texcoord.y;
            }
        };

        struct VertexKeyHasher
        {
            size_t operator()(const VertexKey& key) const noexcept
            {
                size_t h1 = std::hash<float>{}(key.position.x) ^
                    (std::hash<float>{}(key.position.y) << 1) ^
                    (std::hash<float>{}(key.position.z) << 2);

                size_t h2 = std::hash<float>{}(key.normal.x) ^
                    (std::hash<float>{}(key.normal.y) << 1) ^
                    (std::hash<float>{}(key.normal.z) << 2);

                size_t h3 = std::hash<float>{}(key.texcoord.x) ^
                    (std::hash<float>{}(key.texcoord.y) << 1);

                return h1 ^ (h2 << 1) ^ (h3 << 2);
            }
        };

        void readVector3(std::istringstream& line, std::vector<XMFLOAT3>& values)
        {
            XMFLOAT3 value{};
            line >> value.x >> value.y >> value.z;
            values.push_back(value);
        }

        inline void parseTexcoordLine(std::istringstream& iss, std::vector<XMFLOAT2>& texcoords)
        {
            XMFLOAT2 uv{};
            iss >> uv.x >> uv.y;
            uv.x = 1.0f - uv.x;
            uv.y = 1.0f - uv.y;
            texcoords.push_back(uv);
        }

        // OBJ corners are one-based: v, v/vt, v//vn or v/vt/vn. Zero means absent.
        unsigned takeIndex(std::string_view& corner)
        {
            const auto slash = corner.find('/');
            const auto field = corner.substr(0, slash);
            corner.remove_prefix(slash == std::string_view::npos ? corner.size() : slash + 1);
            unsigned index = 0;
            if (!field.empty())
                std::from_chars(field.data(), field.data() + field.size(), index);
            return index;
        }

        inline void handleMaterialLib(
            std::istringstream& iss,
            const std::filesystem::path& fullPath,
            ModelData& model,
            const std::shared_ptr<GraphicsDevice>& graphicsDevice,
            AssetManager* assets)
        {
            std::string mtlFile;
            iss >> mtlFile;
            const std::filesystem::path mtlPath = fullPath.parent_path() / mtlFile;

            if (assets)
            {
                model.materials = assets->getMaterialsFromFile(fullPath.string(), mtlFile);
            }
            else
            {
                DX3D_LOG_INFO("Loading materials (no cache) from: {}", mtlPath.string());
                model.materials = MaterialLoader::loadMTL(mtlPath);
                for (auto& mat : model.materials)
                {
                    if (!mat.diffuseTexturePath.empty())
                    {
                        auto texPath = mtlPath.parent_path() / mat.diffuseTexturePath;
                        mat.diffuseTexture = graphicsDevice->createTexture2D(texPath.string());
                    }
                }
            }
        }

        inline void handleUseMaterial(std::istringstream& iss, ModelData& model, Material& currentMaterial)
        {
            std::string matName;
            iss >> matName;

            if (model.materialGroups.empty())
            {
                model.materialGroups.push_back({ "default", 0u,
                    static_cast<unsigned>(model.indices.size()), -1 });
            }
            else
            {
                model.materialGroups.back().indexCount =
                    static_cast<unsigned>(model.indices.size()) - model.materialGroups.back().startIndex;
            }

            auto it = std::find_if(model.materials.begin(), model.materials.end(),
                [&](const Material& m) { return m.name == matName; });

            if (it != model.materials.end())
            {
                int matIndex = static_cast<int>(std::distance(model.materials.begin(), it));
                model.materialGroups.push_back({ matName,
                    static_cast<unsigned>(model.indices.size()), 0, matIndex });

                currentMaterial = *it;
            }
        }

        struct ObjGeometry
        {
            std::vector<XMFLOAT3> positions, normals;
            std::vector<XMFLOAT2> texcoords;
            std::unordered_map<VertexKey, uint32_t, VertexKeyHasher> vertexLookup;
            XMFLOAT3 minimum{ FLT_MAX, FLT_MAX, FLT_MAX };
            XMFLOAT3 maximum{ -FLT_MAX, -FLT_MAX, -FLT_MAX };

            uint32_t vertexIndex(std::string_view corner, const Material& material, ModelData& model)
            {
                const unsigned position = takeIndex(corner);
                const unsigned uv = takeIndex(corner);
                const unsigned normal = takeIndex(corner);
                VertexKey key{};
                if (position && position <= positions.size())
                    key.position = positions[position - 1];
                if (uv && uv <= texcoords.size())
                {
                    key.texcoord = texcoords[uv - 1];
                    model.hasTexcoords = true;
                }
                if (normal && normal <= normals.size())
                {
                    key.normal = normals[normal - 1];
                    model.hasNormals = true;
                }

                auto [entry, inserted] = vertexLookup.try_emplace(key, static_cast<uint32_t>(model.vertices.size()));
                if (!inserted) return entry->second;

                const auto& rgb = material.diffuseColor;
                model.vertices.emplace_back(key.position, key.normal, key.texcoord, XMFLOAT4(rgb.x, rgb.y, rgb.z, 1.0f));
                minimum.x = std::min(minimum.x, key.position.x);
                minimum.y = std::min(minimum.y, key.position.y);
                minimum.z = std::min(minimum.z, key.position.z);
                maximum.x = std::max(maximum.x, key.position.x);
                maximum.y = std::max(maximum.y, key.position.y);
                maximum.z = std::max(maximum.z, key.position.z);
                return entry->second;
            }

            void addFace(std::istringstream& line, const Material& material, ModelData& model)
            {
                std::string a, b, corner;
                if (!(line >> a >> b >> corner)) return;

                // Triangle fan: reuse the first and previous corners of each triangle.
                const auto first = vertexIndex(a, material, model);
                auto previous = vertexIndex(b, material, model);
                do
                {
                    const auto current = vertexIndex(corner, material, model);
                    model.indices.insert(model.indices.end(), { first, previous, current });
                    previous = current;
                } while (line >> corner);
            }
        };

        void generateSmoothNormals(ModelData& model)
        {
            for (auto& vertex : model.vertices)
                vertex.normal = {};

            for (size_t i = 0; i < model.indices.size(); i += 3)
            {
                const auto a = model.indices[i];
                const auto b = model.indices[i + 1];
                const auto c = model.indices[i + 2];
                const auto origin = XMLoadFloat3(&model.vertices[a].position);
                const auto edge1 = XMVectorSubtract(XMLoadFloat3(&model.vertices[b].position), origin);
                const auto edge2 = XMVectorSubtract(XMLoadFloat3(&model.vertices[c].position), origin);
                const auto faceNormal = XMVector3Normalize(XMVector3Cross(edge1, edge2));

                for (auto index : { a, b, c })
                {
                    auto& normal = model.vertices[index].normal;
                    XMStoreFloat3(&normal, XMVectorAdd(XMLoadFloat3(&normal), faceNormal));
                }
            }

            for (auto& vertex : model.vertices)
                XMStoreFloat3(&vertex.normal, XMVector3Normalize(XMLoadFloat3(&vertex.normal)));
            model.hasNormals = true;
        }
    }

    namespace {
        const char BINARY_SIGNATURE[4] = { 'D', 'X', '3', 'B' };
        const uint32_t BINARY_VERSION = 1;

        template<typename T>
        void writePOD(std::ofstream& out, const T& data) {
            out.write(reinterpret_cast<const char*>(&data), sizeof(T));
        }

        template<typename T>
        void readPOD(std::ifstream& in, T& data) {
            in.read(reinterpret_cast<char*>(&data), sizeof(T));
        }

        void writeString(std::ofstream& out, const std::string& str) {
            uint32_t len = static_cast<uint32_t>(str.size());
            writePOD(out, len);
            if (len > 0) out.write(str.data(), len);
        }

        void readString(std::ifstream& in, std::string& str) {
            uint32_t len = 0;
            readPOD(in, len);
            if (len > 0) {
                str.resize(len);
                in.read(str.data(), len);
            }
            else {
                str.clear();
            }
        }

        template<typename T>
        void writeVector(std::ofstream& out, const std::vector<T>& vec) {
            uint32_t size = static_cast<uint32_t>(vec.size());
            writePOD(out, size);
            if (size > 0) out.write(reinterpret_cast<const char*>(vec.data()), size * sizeof(T));
        }

        template<typename T>
        void readVector(std::ifstream& in, std::vector<T>& vec) {
            uint32_t size = 0;
            readPOD(in, size);
            vec.resize(size);
            if (size > 0) in.read(reinterpret_cast<char*>(vec.data()), size * sizeof(T));
        }
    }

    bool ModelImporter::saveBinary(const std::string& path, const ModelData& data)
    {
        std::ofstream out(path, std::ios::binary);
        if (!out.is_open()) {
            DX3D_LOG_ERROR("Failed to open file for binary saving: {}", path);
            return false;
        }

        // Header & Version
        out.write(BINARY_SIGNATURE, 4);
        writePOD(out, BINARY_VERSION);

        // Global Properties
        writePOD(out, data.boundingBox);
        writePOD(out, data.hasNormals);
        writePOD(out, data.hasTexcoords);
        writeString(out, data.sourcePath);

        // Geometry (Vertices & Indices)
        writeVector(out, data.vertices);
        writeVector(out, data.indices);

        // Materials
        // We cannot write the struct directly because of std::string and pointers
        uint32_t matCount = static_cast<uint32_t>(data.materials.size());
        writePOD(out, matCount);

        for (const auto& mat : data.materials) {
            writeString(out, mat.name);

            // Write POD fields manually to avoid padding/pointer issues
            writePOD(out, mat.diffuseColor);
            writePOD(out, mat.shininess);
            writePOD(out, mat.ambientColor);
            writePOD(out, mat.opacity);
            writePOD(out, mat.specularColor);

            writeString(out, mat.diffuseTexturePath);
        }

        // Material Groups
        uint32_t groupCount = static_cast<uint32_t>(data.materialGroups.size());
        writePOD(out, groupCount);
        for (const auto& grp : data.materialGroups) {
            writeString(out, grp.name);
            writePOD(out, grp.startIndex);
            writePOD(out, grp.indexCount);
            writePOD(out, grp.materialIndex);
        }

        // Material Names List
        uint32_t nameCount = static_cast<uint32_t>(data.materialNames.size());
        writePOD(out, nameCount);
        for (const auto& name : data.materialNames) {
            writeString(out, name);
        }

        DX3D_LOG_INFO("Saved binary model cache: {}", path);
        return true;
    }

    ModelData ModelImporter::loadBinary(const std::string& path)
    {
        ModelData data;
        std::ifstream in(path, std::ios::binary);
        if (!in.is_open()) return data; // Return empty

        // Header & Version Check
        char sig[4]{};
        in.read(sig, 4);
        uint32_t ver = 0;
        readPOD(in, ver);

        if (!in || strncmp(sig, BINARY_SIGNATURE, 4) != 0 || ver != BINARY_VERSION) {
            DX3D_LOG_WARNING("Binary model version mismatch or invalid format: {}", path);
            return data; // Return empty to trigger fallback
        }

        // Global Properties
        readPOD(in, data.boundingBox);
        readPOD(in, data.hasNormals);
        readPOD(in, data.hasTexcoords);
        readString(in, data.sourcePath);

        // Geometry
        readVector(in, data.vertices);
        readVector(in, data.indices);

        // Materials
        uint32_t matCount = 0;
        readPOD(in, matCount);
        data.materials.reserve(matCount);

        for (uint32_t i = 0; i < matCount; ++i) {
            Material mat;
            readString(in, mat.name);

            readPOD(in, mat.diffuseColor);
            readPOD(in, mat.shininess);
            readPOD(in, mat.ambientColor);
            readPOD(in, mat.opacity);
            readPOD(in, mat.specularColor);

            readString(in, mat.diffuseTexturePath);

            data.materials.push_back(std::move(mat));
        }

        // Material Groups
        uint32_t groupCount = 0;
        readPOD(in, groupCount);
        data.materialGroups.reserve(groupCount);
        for (uint32_t i = 0; i < groupCount; ++i) {
            MaterialGroup grp;
            readString(in, grp.name);
            readPOD(in, grp.startIndex);
            readPOD(in, grp.indexCount);
            readPOD(in, grp.materialIndex);
            data.materialGroups.push_back(grp);
        }

        // Material Names
        uint32_t nameCount = 0;
        readPOD(in, nameCount);
        data.materialNames.reserve(nameCount);
        for (uint32_t i = 0; i < nameCount; ++i) {
            std::string name;
            readString(in, name);
            data.materialNames.push_back(name);
        }

        if (!in) return {};

        if (m_assets)
        {
            const auto folder = std::filesystem::path(path).parent_path();
            for (auto& material : data.materials)
                if (!material.diffuseTexturePath.empty())
                    material.diffuseTexture = m_assets->getTexture((folder / material.diffuseTexturePath).string());
        }
        DX3D_LOG_INFO("Loaded binary model: {} ({} verts)", path, data.vertices.size());
        return data;
    }

    ModelData ModelImporter::loadOBJ(const std::string& relativePath)
    {
        ModelData model;
        model.sourcePath = relativePath;

        std::filesystem::path fullPath = std::filesystem::path("DX3D/Assets") / relativePath;
        std::ifstream file(fullPath);
        if (!file.is_open())
        {
            DX3D_LOG_ERROR("Failed to open OBJ file: {}", fullPath.string());
            return model;
        }

        DX3D_LOG_INFO("Loading model: {}", fullPath.string());

        ObjGeometry geometry;
        Material currentMaterial;
        std::string line;
        while (std::getline(file, line))
        {
            if (const auto comment = line.find('#'); comment != std::string::npos)
                line.resize(comment);

            std::istringstream iss(line);
            std::string prefix;
            if (!(iss >> prefix)) continue;

            if (prefix == "v") readVector3(iss, geometry.positions);
            else if (prefix == "vn") readVector3(iss, geometry.normals);
            else if (prefix == "vt") parseTexcoordLine(iss, geometry.texcoords);
            else if (prefix == "f") geometry.addFace(iss, currentMaterial, model);
            else if (prefix == "mtllib") handleMaterialLib(iss, fullPath, model, m_graphicsDevice, m_assets);
            else if (prefix == "usemtl") handleUseMaterial(iss, model, currentMaterial);
        }
        file.close();

        if (!model.materialGroups.empty())
        {
            model.materialGroups.back().indexCount =
                static_cast<unsigned>(model.indices.size()) - model.materialGroups.back().startIndex;
        }

        if (!model.vertices.empty())
            model.boundingBox = { geometry.minimum, geometry.maximum };

        if (!model.hasNormals && !model.indices.empty())
            generateSmoothNormals(model);

        DX3D_LOG_INFO(
            "Loaded {} vertices, {} indices ({} tris) from {} | Normals:{} UVs:{}",
            model.vertices.size(),
            model.indices.size(),
            model.indices.size() / 3,
            fullPath.string(),
            model.hasNormals ? "Y" : "N",
            model.hasTexcoords ? "Y" : "N"
        );

        return model;
    }
}
