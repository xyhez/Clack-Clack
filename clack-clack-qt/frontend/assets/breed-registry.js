/*
 * 品种注册表。
 *
 * 内置品种仍由 index.js 与 settings-panel.js 的原有逻辑处理；本模块只负责把
 * breeds/manifest.json 里声明的品种模块动态加载进来，并把它们注入原有的
 * 调色板表、绘制钩子与设置面板列表，从而让「远程下发一只新猫」成为可能。
 *
 * 设计约束：
 * 1. 清单或模块缺失、加载失败时必须静默降级，内置品种不能受影响。
 * 2. 清单路径与模块路径都必须是同目录下的相对路径，拒绝含 .. 的路径。
 * 3. 注册表只保存数据，绘制函数由品种模块提供。
 */

/** @type {Map<string, {id: string, palette: object, hooks: object, names: object}>} */
const breeds = new Map();

/** 同一页面里 index.js 与 settings-panel.js 都会加载清单，这里合并成一次请求。 */
let loadPromise = null;

/**
 * 注册一个品种。
 * @param {{id: string, palette: object, hooks?: object, names?: object}} definition
 * @returns {boolean} 是否注册成功
 */
export function registerBreed(definition) {
  if (!definition || typeof definition.id !== "string" || !definition.id) {
    return false;
  }
  if (!definition.palette || typeof definition.palette !== "object") {
    return false;
  }

  breeds.set(definition.id, {
    id: definition.id,
    palette: definition.palette,
    hooks: definition.hooks && typeof definition.hooks === "object" ? definition.hooks : {},
    names: definition.names && typeof definition.names === "object" ? definition.names : {},
  });
  return true;
}

/**
 * 已注册的品种 id 列表。
 * @returns {string[]}
 */
export function breedIds() {
  return [...breeds.keys()];
}

/**
 * 按调色板查绘制钩子。
 *
 * 调色板在注册时会被打上 __breedId 标记，index.js 里通过展开语法复制调色板时
 * 该标记会一并保留，因此这里可以安全地按标记反查。
 *
 * @param {string} name 钩子名，例如 body / head / eyeOutline / limbGradient / tailBands
 * @param {object} palette 当前绘制使用的调色板
 * @returns {Function|null}
 */
export function breedHook(name, palette) {
  if (!palette || typeof palette.__breedId !== "string") {
    return null;
  }
  const entry = breeds.get(palette.__breedId);
  const hook = entry && entry.hooks[name];
  return typeof hook === "function" ? hook : null;
}

/**
 * 取品种显示名，优先中文，其次英文，最后回落到给定值。
 * @param {string} id 品种 id
 * @param {string} fallback 找不到时的回落值
 * @returns {string}
 */
export function breedName(id, fallback) {
  const entry = breeds.get(id);
  if (!entry) {
    return fallback;
  }
  return entry.names.zh || entry.names.en || fallback || id;
}

/**
 * 把已注册品种写进渲染器的调色板表与虹膜表。
 * @param {object} palettes index.js 的 It
 * @param {object} irises index.js 的 pi
 */
export function installInto(palettes, irises) {
  for (const [id, entry] of breeds) {
    entry.palette.__breedId = id;
    palettes[id] = entry.palette;
    if (irises && entry.palette.iris) {
      irises[id] = entry.palette.iris;
    }
  }
}

/**
 * 把已注册品种写进设置面板的「id → 名称」表。
 * @param {object} names settings-panel.js 的 Ye
 */
export function installPanel(names) {
  for (const [id] of breeds) {
    if (!Object.prototype.hasOwnProperty.call(names, id)) {
      names[id] = breedName(id, id);
    }
  }
}

/**
 * 给设置面板的品种下拉框补上已注册品种。
 * @param {Array<[string, string]>} entries 原有「id → 名称」条目
 * @returns {Array<[string, string]>}
 */
export function withExtra(entries) {
  const known = new Set(entries.map(([id]) => id));
  const extra = breedIds()
    .filter((id) => !known.has(id))
    .map((id) => [id, breedName(id, id)]);
  return [...entries, ...extra];
}

/**
 * 读取 breeds/manifest.json 并动态加载其中声明的品种模块。
 *
 * 清单缺失或任一模块加载失败都不会抛错，只跳过对应品种。
 *
 * @param {string} base 清单所在目录，相对当前模块
 * @returns {Promise<string[]>} 成功注册的品种 id
 */
export function loadBreedManifest(base = "./breeds/") {
  if (!loadPromise) {
    loadPromise = doLoad(base);
  }
  return loadPromise;
}

// fetch 的相对地址按文档 URL 解析，import 的相对地址按模块 URL 解析，两者不一致，
// 因此这里统一用 import.meta.url 显式解析成绝对地址。
function resolve(base, relative) {
  return new URL(base + relative, import.meta.url).href;
}

async function doLoad(base) {
  let manifest;
  try {
    const response = await fetch(resolve(base, "manifest.json"), { cache: "no-store" });
    if (!response.ok) {
      return [];
    }
    manifest = await response.json();
  } catch (error) {
    console.warn("[breeds] 未读取到品种清单，使用内置品种", error);
    return [];
  }

  const list = manifest && Array.isArray(manifest.breeds) ? manifest.breeds : [];
  const loaded = [];

  for (const item of list) {
    if (!item || typeof item.id !== "string" || typeof item.module !== "string") {
      continue;
    }
    if (item.module.includes("..") || item.module.startsWith("/")) {
      console.warn("[breeds] 拒绝非法模块路径", item.module);
      continue;
    }

    try {
      const module = await import(resolve(base, item.module));
      const definition = module.breed || module.default;
      if (!definition) {
        console.warn("[breeds] 模块未导出 breed 定义", item.id);
        continue;
      }
      const merged = {
        ...definition,
        id: definition.id || item.id,
        names: { ...(item.names || {}), ...(definition.names || {}) },
      };
      if (registerBreed(merged)) {
        loaded.push(merged.id);
      }
    } catch (error) {
      console.warn("[breeds] 品种模块加载失败", item.id, error);
    }
  }

  if (loaded.length) {
    console.info("[breeds] 已加载远程品种", loaded.join(", "));
  }
  return loaded;
}
