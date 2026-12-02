// Offline conversion of the winter scene GLBs.
if (process.argv[2] === '--character') {
    const path = require('node:path');
    const { spawnSync } = require('node:child_process');
    const result = spawnSync(process.env.PYTHON || 'python',
        [path.join(__dirname, 'prepare-about-winter-character.py'), ...process.argv.slice(3)], { stdio: 'inherit' });
    if (result.error) console.error(result.error.message);
    process.exit(result.status ?? 1);
}
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { spawnSync } = require('node:child_process');
const { deflateSync } = require('node:zlib');
const { MeshoptDecoder } = require('meshoptimizer/decoder');
const { PNG } = require('pngjs');
const enlargeTreeBulbs = require('./prepare-about-winter-bulbs.cjs');

const models = ['christmas-tree', 'christmas-tree-lod1', 'snowman', 'sack-of-presents', 'open-book'];
const [basisExecutable, source, destination] = process.argv.slice(2);
const componentCount = { SCALAR: 1, VEC2: 2, VEC3: 3, VEC4: 4 };
const components = {
    5120: [1, 'readInt8', 127], 5121: [1, 'readUInt8', 255],
    5122: [2, 'readInt16LE', 32767], 5123: [2, 'readUInt16LE', 65535],
    5125: [4, 'readUInt32LE', 4294967295], 5126: [4, 'readFloatLE', 1],
};
const Head = 16;
const LeftArm = 32;
const RightArm = 64;

function delta(a, b) { return a.map((v, i) => v - b[i]); }
function dot(a, b) { return a.reduce((sum, v, i) => sum + v*b[i], 0); }
function cross(a, b) {
    return [a[1]*b[2] - a[2]*b[1], a[2]*b[0] - a[0]*b[2], a[0]*b[1] - a[1]*b[0]];
}
function unit(a) { return a.map(v => v/Math.hypot(...a)); }

function armTransform(shoulder, oldTip, newTip) {
    const source = unit(delta(oldTip, shoulder));
    const target = unit(delta(newTip, shoulder));
    const axis = cross(source, target);
    const cosine = dot(source, target);
    const rotate = v => {
        const skew = cross(axis, v);
        const twice = cross(axis, skew);
        return v.map((value, i) => value + skew[i] + twice[i]/(1 + cosine));
    };
    return {
        position: value => rotate(delta(value, shoulder)).map((v, i) => shoulder[i] + v),
        normal: rotate,
    };
}

function snowmanGroups(positions, indices) {
    // UV seams can duplicate vertices. Weld them for classification without changing the UVs.
    const parents = positions.map((_, i) => i);
    function root(index) {
        while (parents[index] !== index) {
            parents[index] = parents[parents[index]];
            index = parents[index];
        }
        return index;
    }
    const welded = new Map();
    positions.forEach((v, i) => {
        const key = v.join(',');
        if (welded.has(key)) parents[i] = welded.get(key);
        else welded.set(key, i);
    });
    for (let i = 0; i < indices.length; i += 3) {
        const anchor = root(indices[i]);
        parents[root(indices[i + 1])] = anchor;
        parents[root(indices[i + 2])] = anchor;
    }
    const groups = new Map();
    positions.forEach(([x, y], i) => {
        const key = root(i);
        const group = groups.get(key) || { minX: x, maxX: x, minY: y };
        group.minX = Math.min(x, group.minX);
        group.maxX = Math.max(x, group.maxX);
        group.minY = Math.min(y, group.minY);
        groups.set(key, group);
    });
    return positions.map((_, i) => {
        const group = groups.get(root(i));
        if (group.minY > 1.085 && group.minX > -0.25 && group.maxX < 0.25) return Head;
        if (group.minX < -0.43 && group.maxX < -0.15) return LeftArm;
        if (group.maxX > 0.43 && group.minX > 0.15) return RightArm;
        return 0;
    });
}

function openModel(file) {
    const bytes = fs.readFileSync(file);
    if (bytes.toString('ascii', 0, 4) !== 'glTF' || bytes.readUInt32LE(4) !== 2)
        throw new Error(`Invalid GLB: ${file}`);
    const jsonLength = bytes.readUInt32LE(12);
    const gltf = JSON.parse(bytes.toString('utf8', 20, 20 + jsonLength));
    const binary = bytes.subarray(28 + jsonLength);
    const buffers = gltf.bufferViews.map(view => {
        const ext = view.extensions?.EXT_meshopt_compression;
        if (!ext) return binary.subarray(view.byteOffset || 0, (view.byteOffset || 0) + view.byteLength);
        const decoded = Buffer.alloc(ext.count * ext.byteStride);
        MeshoptDecoder.decodeGltfBuffer(decoded, ext.count, ext.byteStride,
            binary.subarray(ext.byteOffset, ext.byteOffset + ext.byteLength), ext.mode, ext.filter);
        return decoded;
    });
    function accessor(index) {
        const a = gltf.accessors[index];
        const count = componentCount[a.type];
        const [size, read, maximum] = components[a.componentType];
        const view = gltf.bufferViews[a.bufferView];
        const buffer = buffers[a.bufferView];
        const stride = view.byteStride || size * count;
        return Array.from({ length: a.count }, (_, i) =>
            Array.from({ length: count }, (_, c) => {
                const v = buffer[read]((a.byteOffset || 0) + stride*i + size*c);
                return a.normalized ? Math.max(-1, v / maximum) : v;
            }));
    }
    return { gltf, buffers, accessor };
}

function decodeTexture(bytes, masked, scratch, name) {
    const input = path.join(scratch, name + '.ktx2');
    fs.writeFileSync(input, bytes);
    const result = spawnSync(path.resolve(basisExecutable),
        ['-unpack', '-no_ktx', '-format_only', masked ? '1' : '0', input],
        { cwd: scratch, encoding: 'utf8' });
    if (result.status !== 0) throw new Error(result.error || result.stdout || result.stderr);
    const files = fs.readdirSync(scratch);
    const rgb = files.find(file => file.startsWith(name + '_unpacked_rgb_') && file.endsWith('_0_0_0000.png'));
    const rgba = files.find(file => file.startsWith(name + '_unpacked_rgba_') && file.endsWith('_0_0000.png'));
    if (masked && !rgba) throw new Error(`Alpha channel missing: ${name}`);
    const pixels = PNG.sync.read(fs.readFileSync(path.join(scratch, rgba || rgb)));
    if (masked && name.startsWith('christmas-tree-')) {
        // Lift the needle tones for cold night lighting while retaining the cutout mask.
        for (let i = 0; i < pixels.data.length; i += 4) {
            pixels.data[i] = Math.min(255, pixels.data[i]*1.18 + 4);
            pixels.data[i + 1] = Math.min(255, pixels.data[i + 1]*1.27 + 8);
            pixels.data[i + 2] = Math.min(255, pixels.data[i + 2]*1.25 + 9);
        }
    }
    console.log(`  ${name}: ${pixels.width}x${pixels.height}, ${masked ? 'RGBA' : 'RGB'}`);
    return PNG.sync.write(pixels, { colorType: masked ? 6 : 2 });
}

function convert(name, scratch) {
    const { gltf, buffers, accessor } = openModel(path.join(source, name + '.glb'));
    const textures = new Map();
    const lights = [];
    const parts = [];
    const bounds = [Infinity, Infinity, Infinity, -Infinity, -Infinity, -Infinity];
    for (const node of gltf.nodes) {
        // Remove the straw goats and stars as a group. The scene supplies its own topper.
        const nodeName = node.name?.replace(/_lod1$/, '');
        if (node.mesh === undefined || (name.startsWith('christmas-tree') &&
            (nodeName === 'ornaments' || nodeName === 'stand'))) continue;
        const [sx, sy, sz] = node.scale || [1, 1, 1];
        const translation = node.translation || [0, 0, 0];
        if (node.matrix || node.rotation || sx !== sy || sy !== sz || sx <= 0)
            throw new Error(`Unexpected transform in ${name}`);
        for (const primitive of gltf.meshes[node.mesh].primitives) {
            if (primitive.mode !== 4) throw new Error('Expected triangles');
            const material = gltf.materials[primitive.material];
            const pbr = material.pbrMetallicRoughness || {};
            const flags = (material.alphaMode === 'MASK' ? 1 : 0) |
                (material.doubleSided ? 2 : 0) | (material.name === 'bulb' ? 4 : 0) |
                (node.name === 'scarf' ? 8 : 0);
            let texture = 0;
            const textureInfo = pbr.baseColorTexture;
            if (textureInfo) {
                const imageIndex = gltf.textures[textureInfo.index].extensions.KHR_texture_basisu.source;
                if (!textures.has(imageIndex)) {
                    const image = gltf.images[imageIndex];
                    const png = decodeTexture(buffers[image.bufferView], !!(flags & 1), scratch,
                        `${name}-${imageIndex}`);
                    textures.set(imageIndex, { index: textures.size + 1, png });
                }
                texture = textures.get(imageIndex).index;
            }
            const a = primitive.attributes;
            const positions = accessor(a.POSITION).map(value =>
                value.map((v, axis) => sx*v + translation[axis]));
            const normals = accessor(a.NORMAL);
            const uvs = textureInfo && accessor(a.TEXCOORD_0);
            const colors = a.COLOR_0 !== undefined && accessor(a.COLOR_0);
            const indices = accessor(primitive.indices).flat();
            if (positions.length > 65535 || indices.some(i => i >= positions.length))
                throw new Error('Invalid mesh indices');
            const groups = name === 'snowman' && !(flags & 8) ? snowmanGroups(positions, indices) : null;
            const left = groups && armTransform([-0.195, 0.929, -0.025], [-0.69, 0.987, -0.068], [-0.254, 0.863, 0.47]);
            const right = groups && armTransform([0.203, 0.924, -0.012], [0.686, 1.082, -0.061], [0.265, 0.866, 0.47]);
            const vertices = Buffer.alloc(36 * positions.length);
            const factor = pbr.baseColorFactor || [1, 1, 1, 1];
            const uv = textureInfo?.extensions?.KHR_texture_transform || {};
            if (uv.rotation || (uv.texCoord || textureInfo?.texCoord || 0) !== 0)
                throw new Error('Unexpected base-color UV mapping');
            positions.forEach((value, i) => {
                const transform = groups?.[i] === LeftArm ? left : groups?.[i] === RightArm ? right : null;
                const xyz = transform ? transform.position(value) : value;
                xyz.forEach((v, axis) => {
                    bounds[axis] = Math.min(bounds[axis], v);
                    bounds[axis + 3] = Math.max(bounds[axis + 3], v);
                });
                const normalLength = Math.hypot(...normals[i]);
                if (!normalLength) throw new Error(`Zero normal in ${name}`);
                const normal = (transform ? transform.normal(normals[i]) : normals[i]).map(v => v / normalLength);
                const texcoord = uvs ? uvs[i].map((v, axis) =>
                    v*(uv.scale?.[axis] ?? 1) + (uv.offset?.[axis] ?? 0)) : [0, 0];
                [...xyz, ...normal, ...texcoord].forEach((v, n) =>
                    vertices.writeFloatLE(v, 36*i + 4*n));
                factor.forEach((v, c) => {
                    const linear = v*(colors && colors[i][c] !== undefined ? colors[i][c] : 1);
                    const srgb = c === 3 ? linear : Math.pow(linear, 1/2.2);
                    vertices.writeUInt8(Math.round(Math.min(1, srgb)*255), 36*i + 32 + c);
                });
            });
            const bulbs = (flags & 4) ? enlargeTreeBulbs(vertices, indices) : null;
            if (bulbs) lights.push(...bulbs.lights);
            const sections = new Map();
            for (const index of indices) {
                const section = bulbs?.groups[index] ?? groups?.[index] ?? 0;
                if (!sections.has(section)) sections.set(section, []);
                sections.get(section).push(index);
            }
            for (const [section, sectionIndices] of sections) {
                const local = new Map();
                const vertexSlices = [];
                const indexBytes = Buffer.alloc(2 * sectionIndices.length);
                sectionIndices.forEach((index, i) => {
                    if (!local.has(index)) {
                        local.set(index, local.size);
                        vertexSlices.push(vertices.subarray(index*36, index*36 + 36));
                    }
                    indexBytes.writeUInt16LE(local.get(index), 2*i);
                });
                const header = Buffer.alloc(20);
                [local.size, sectionIndices.length, texture, flags | section].forEach((v, n) =>
                    header.writeUInt32LE(v, 4*n));
                header.writeFloatLE(flags & 1 ? 0.42 : (material.alphaCutoff ?? 0.5), 16);
                parts.push({ header, vertices: Buffer.concat(vertexSlices), indexBytes,
                    triangles: sectionIndices.length / 3 });
            }
        }
    }
    const header = Buffer.alloc(12);
    header.write('AWM1');
    header.writeUInt32LE(textures.size, 4);
    header.writeUInt32LE(parts.length, 8);
    const textureData = [...textures.values()].flatMap(({ png }) => {
        const size = Buffer.alloc(4);
        size.writeUInt32LE(png.length);
        return [size, png];
    });
    const data = Buffer.concat([header, ...textureData,
        ...parts.flatMap(({ header, vertices, indexBytes }) => [header, vertices, indexBytes]),
        enlargeTreeBulbs.writeLights(lights)]);
    const compressed = deflateSync(data, { level: 9 });
    const envelope = Buffer.alloc(8);
    envelope.write('AWZ1');
    envelope.writeUInt32LE(data.length, 4);
    const resource = Buffer.concat([envelope, compressed]);
    fs.writeFileSync(path.join(destination, name + '.awm'), resource);
    console.log(`${name}: ${parts.reduce((sum, p) => sum + p.triangles, 0)} triangles, ${resource.length} bytes (unpacked ${data.length})`, bounds);
}

async function main() {
    if (!basisExecutable || !source || !destination)
        throw new Error('Usage: node prepare-about-winter.cjs <basisu executable> <source dir> <output dir>');
    await MeshoptDecoder.ready;
    const scratch = fs.mkdtempSync(path.join(os.tmpdir(), 'fbe-about-models-'));
    try {
        fs.mkdirSync(destination, { recursive: true });
        for (const name of models) convert(name, scratch);
    } finally {
        fs.rmSync(scratch, { recursive: true });
    }
}

main().catch(error => { console.error(error); process.exitCode = 1; });
