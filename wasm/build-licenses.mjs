// Writes ou-render.LICENSES.txt, all notices to distribute with ou-render.wasm, from THIRD_PARTY_NOTICES.md and the licenses.
// usage: node wasm/build-licenses.mjs
import { readFileSync, writeFileSync } from 'node:fs'

const read = path => readFileSync(new URL(`../${path}`, import.meta.url), 'utf8').replaceAll('\r\n', '\n')
const heading = (title, line) => `${line.repeat(80)}\n${title}\n${line.repeat(80)}`

/** The files that the notices link to. Their full texts go to the end. */
const linked = new Map()

/** Markdown as plain text. Code blocks, which hold the licenses, stay as they are. */
function plain(markdown) {
    return markdown.split(/^```\n([^]*?)^```$/m).map((part, i) => i % 2 ? part.trimEnd() : part
        .replace(/\[([^\]]+)\]\(([^)]+)\)/g, (_, text, target) => {
            if (/^https?:/.test(target)) return `${text} (${target})`
            if (!linked.has(target)) linked.set(target, text)
            return `${text} (full text below)`
        })
        .replace(/<(https?:[^>]+)>/g, '$1')
        .replace(/^## (.+)$/gm, (_, title) => heading(title, '-'))
        .replace(/^### (.+)$/gm, (_, title) => `${title}\n${'-'.repeat(title.length)}`)
        .replaceAll('`', '')).join('').trim()
}

const notices = read('THIRD_PARTY_NOTICES.md')
const components = notices.slice(notices.search(/^## /m))
const origin = notices.match(/^Except for the Zig runtime, [^]*?(?=\n\n)/m)
if (!origin || !components.startsWith('## OpenUtau\n')) throw new Error('THIRD_PARTY_NOTICES.md is not laid out as expected')

const zig = read('wasm/requirements.txt').match(/^ziglang==(\d+\.\d+\.\d+)/m)[1]
if (!components.includes(`shipped with Zig ${zig},`)) throw new Error(`THIRD_PARTY_NOTICES.md does not name Zig ${zig}`)

const parts = [
    heading('Licenses of ou-render.wasm', '='),
    `These are the notices for the software in ou-render.wasm, from ou-render-kit:
https://github.com/astj/ou-render-kit

Distribute this text together with ou-render.wasm. Paths in it are those of the source code in that repository.
No neural network models are included in ou-render.wasm.`,
    heading('ou-render-kit', '-'),
    plain('The code of ou-render-kit is under the MIT License, except for what is in `Hifisampler/`. That part derives from\n'
        + 'hifisampler and is under the [Apache License 2.0](Hifisampler/LICENSE).'),
    read('LICENSE').trim(),
    heading('Third-party software', '='),
    plain(origin[0]),
    plain(components),
    heading('Full texts', '='),
]
for (const [path, title] of linked) parts.push(heading(title, '-'), read(path).replace(/^\n+/, '').trimEnd())
writeFileSync(new URL('ou-render.LICENSES.txt', import.meta.url), parts.join('\n\n') + '\n')
