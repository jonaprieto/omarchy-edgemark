let counter = 0;

async function diagram(source, style) {
    mermaid.initialize({
        startOnLoad: false, securityLevel: 'strict', theme: 'base', fontFamily: style.font, suppressErrorRendering: true,
        htmlLabels: false, flowchart: { htmlLabels: false, useMaxWidth: false },
        themeVariables: { darkMode: style.dark, background: style.background, primaryColor: style.surface, primaryTextColor: style.text,
                          primaryBorderColor: style.accent, lineColor: style.muted, textColor: style.text, fontFamily: style.font }
    });
    const { svg } = await mermaid.render('d' + ++counter, source);
    const holder = document.createElement('div');
    holder.innerHTML = svg;
    const element = holder.querySelector('svg');
    const box = element.viewBox.baseVal;
    element.setAttribute('width', box.width);
    element.setAttribute('height', box.height);
    element.style.maxWidth = '';
    return { element, width: box.width, height: box.height };
}

async function formula(source, style, display) {
    await MathJax.startup.promise;
    const holder = await MathJax.tex2svgPromise(source, { display });
    const failed = holder.querySelector('[data-mjx-error]');
    if (failed) throw new Error(failed.getAttribute('data-mjx-error'));
    const element = holder.querySelector('svg');
    const ex = style.size * 0.45;
    const width = parseFloat(element.getAttribute('width')) * ex, height = parseFloat(element.getAttribute('height')) * ex;
    element.setAttribute('width', width);
    element.setAttribute('height', height);
    element.setAttribute('color', style.text);
    return { element, width, height };
}

async function picture({ element, width, height }) {
    const url = 'data:image/svg+xml;charset=utf-8,' + encodeURIComponent(new XMLSerializer().serializeToString(element));
    const image = new Image();
    await new Promise((resolve, reject) => {
        image.onload = resolve;
        image.onerror = () => reject(new Error('The picture could not be drawn'));
        image.src = url;
    });
    const scale = Math.min(2, 8000 / Math.max(width, height));
    const canvas = document.createElement('canvas');
    canvas.width = Math.ceil(width * scale);
    canvas.height = Math.ceil(height * scale);
    canvas.getContext('2d').drawImage(image, 0, 0, canvas.width, canvas.height);
    return { png: canvas.toDataURL('image/png').split(',')[1], width: Math.ceil(width), height: Math.ceil(height) };
}

async function article(source, style) {
    const held = [];
    const hold = make => { held.push(make); return `\u0002${held.length - 1}\u0003`; };
    const literal = [];
    const keep = text => { literal.push(text); return `\u0004${literal.length - 1}\u0005`; };
    const release = text => text.replace(/\u0004(\d+)\u0005/g, (_, i) => literal[i]);
    let text = source.replace(/^( {0,3})(`{3,}|~{3,})([^\n]*)\n([\s\S]*?)\n {0,3}\2[`~]*[ \t]*$/gm, (all, indent, fence, info, body) =>
        info.trim().toLowerCase() === 'mermaid' ? '\n' + hold(() => diagram(body, style)) + '\n' : keep(all));
    text = text.replace(/(`+)(?!`)[^\n]*?[^`]\1(?!`)/g, keep);
    text = text.replace(/\$\$([\s\S]+?)\$\$/g, (_, body) => hold(() => formula(release(body), style, true)));
    text = text.replace(/(^|[^\\$\w])\$(?=\S)([^$\n]+?)\$(?![\d$])/g, (_, before, body) => before + hold(() => formula(release(body), style, false)));
    text = release(text);
    const renderer = {
        code({ text: code, lang }) {
            const language = (lang || '').split(/\s/)[0];
            const html = hljs.getLanguage(language) ? hljs.highlight(code, { language, ignoreIllegals: true }).value
                : code.replace(/&/g, '&amp;').replace(/</g, '&lt;');
            return `<pre><code>${html}</code></pre>`;
        }
    };
    const instance = new marked.Marked({ gfm: true, renderer });
    let html = instance.parse(text).replace(/==(?=\S)([^=\n]+)==/g, '<mark>$1</mark>');
    for (let i = 0; i < held.length; ++i) {
        let drawn;
        try {
            drawn = (await held[i]()).element.outerHTML;
        } catch (error) {
            drawn = `<em>${String(error.message).replace(/&/g, '&amp;').replace(/</g, '&lt;')}</em>`;
        }
        html = html.replace(`\u0002${i}\u0003`, () => drawn);
    }
    return { html };
}

async function run(job) {
    let result;
    try {
        if (job.kind === 'mermaid') result = await picture(await diagram(job.source, job.style));
        else if (job.kind === 'math') result = await picture(await formula(job.source, job.style, true));
        else if (job.kind === 'inline') result = await picture(await formula(job.source, job.style, false));
        else result = await article(job.source, job.style);
    } catch (error) {
        result = { error: String(error && error.message || error) };
    }
    console.info('EDGEMARK ' + JSON.stringify(Object.assign({ id: job.id }, result)));
}
