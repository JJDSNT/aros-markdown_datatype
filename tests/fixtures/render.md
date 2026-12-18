# Markdown no AROS

Um documento nativo, sem navegador. **Texto em negrito**, *itálico* e ~~riscado~~, com acentuação em português: ação, coração e informação.

## Recursos de formatação

> A composição dos glifos usa HarfBuzz; o desenho usa Cairo e FreeType.

- Títulos e parágrafos
- Listas e citações
- [Documentação do projeto](https://github.com/JJDSNT/aros-markdown_datatype)
- [Ir para blocos de código](#blocos-de-c%C3%B3digo)

1. Analisar o Markdown
2. Organizar o documento
3. Renderizar os glifos

- [x] Layout portátil
- [x] Renderização gráfica
- [ ] Integração nativa com MultiView

---

## Tabelas GFM

| Etapa | Resultado | Testes |
| :--- | :---: | ---: |
| Modelo semântico | Host OK | 20 |
| Layout portátil | Host OK | 20 |
| Seleção, cópia e navegação | Host OK | 8 |
| Composição de glifos | Host OK | 6 |
| Renderização Cairo e controlador | Host OK | 17 |
| Segmentação Unicode opcional | Host OK | 5 |
| Integração AROS | **Pendente** | — |

| Recurso | Descrição |
| :--- | :--- |
| Reflow | Colunas ajustam a largura; textos longos quebram dentro das células. |
| Alinhamento | Esquerda, centro e direita conforme a sintaxe Markdown. |

## Tipografia

office, AV, fi, fl, á, á — composição com fontes reais.

```c
amdt_document *doc = NULL;
amdt_parse(text, length, &options, &doc);
```

## Blocos de código

Cercas com til e com crase são equivalentes e preservam a linguagem.

~~~c
int	count = 1;
int	length = 20;
~~~

```python
print("Código com crases")
```

~~~javascript
const mensagem = "Olá, AROS";
console.log(mensagem); // Exibir mensagem
~~~

~~~json
{"status": true, "testes": 76}
~~~

[Voltar ao início](#)
