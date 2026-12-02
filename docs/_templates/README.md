# Sphinx templates

Overrides of the furo theme's templates, found through `templates_path`
in `docs/conf.py`. Sphinx does not build this folder as pages.

- `page.html` extends furo's page and appends the footer line
  `© <year> Sebastien Rousseau`, with the name linked to
  <https://sebastienrousseau.com/>, on every page. Furo HTML-escapes the
  `copyright` setting, so the link cannot be set there; `conf.py`
  turns furo's own copyright line off (`html_show_copyright = False`).
