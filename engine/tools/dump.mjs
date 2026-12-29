// Hilfsfunktion zur Fehlersuche: sichtbare Bedienelemente einer Seite auflisten.
export async function dumpControls(page, { match = null, scope = 'body' } = {}) {
  const rows = await page.evaluate(
    ({ scope }) => {
      const seen = [];
      const root = document.querySelector(scope) || document.body;
      const walk = (node) => {
        for (const el of node.querySelectorAll('*')) {
          if (el.shadowRoot) walk(el.shadowRoot);
          const tag = el.tagName.toLowerCase();
          const role = el.getAttribute('role');
          const cls = typeof el.className === 'string' ? el.className : '';
          const hint = /thumb|cover|still|titelbild/i.test(`${tag} ${el.id} ${cls} ${el.getAttribute('aria-label') || ''}`);
          const interesting =
            ['button', 'input', 'textarea', 'select'].includes(tag) ||
            ['button', 'textbox', 'radio', 'checkbox', 'combobox', 'dialog', 'menuitem', 'switch', 'option', 'tab'].includes(role) ||
            el.getAttribute('contenteditable') === 'true' ||
            hint;
          if (!interesting) continue;
          const r = el.getBoundingClientRect();
          const visible = r.width > 0 && r.height > 0;
          if (!visible && tag !== 'input') continue;
          const attrs = ['id', 'name', 'type', 'role', 'aria-label', 'aria-disabled', 'aria-selected', 'data-e2e', 'accept', 'disabled']
            .map((a) => (el.hasAttribute(a) ? `${a}="${el.getAttribute(a)}"` : ''))
            .filter(Boolean)
            .join(' ');
          const text = (el.innerText || '').replace(/\s+/g, ' ').trim().slice(0, 50);
          seen.push(`<${tag}${cls ? ` .${cls.split(/\s+/).slice(0, 3).join('.')}` : ''} ${attrs}>${text ? ` "${text}"` : ''}${visible ? '' : ' (hidden)'}`);
        }
      };
      walk(root);
      return seen;
    },
    { scope },
  );
  const out = [...new Set(rows)].filter((r) => !match || match.test(r));
  return out.join('\n');
}
