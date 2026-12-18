# Markdown no AROS

Um documento nativo, sem navegador. **Texto em negrito**, *itálico* e ~~riscado~~, com acentuação em português: ação, coração e informação.

## Recursos de formatação

> A composição dos glifos usa HarfBuzz; o desenho usa Cairo e FreeType.

- Títulos e parágrafos
- Listas e citações
- [Documentação do projeto](https://github.com/JJDSNT/aros-markdown_datatype)

1. Analisar o Markdown
2. Organizar o documento
3. Renderizar os glifos

- [x] Layout portátil
- [x] Renderização gráfica
- [ ] Integração nativa com MultiView

---

## Tipografia

office, AV, fi, fl, á, á — composição com fontes reais.

```c
amdt_document *doc = NULL;
amdt_parse(text, length, &options, &doc);
```
