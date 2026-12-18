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

## Tabelas GFM

| Etapa | Resultado | Testes |
| :--- | :---: | ---: |
| Modelo semântico | Host OK | 19 |
| Layout portátil | Host OK | 18 |
| Seleção, cópia e sintaxe | Host OK | 6 |
| Composição de glifos | Host OK | 6 |
| Renderização Cairo | Host OK | 10 |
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
{"status": true, "testes": 59}
~~~
