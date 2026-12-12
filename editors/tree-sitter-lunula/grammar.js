/**
 * Tree-sitter grammar for Lunula, from the reader in lunula.c (rd, rdseq, delim).
 * A name runs until a delimiter: whitespace, a comma, ( ) [ ] { } " ; ` ~. So x' and a/b are names.
 * `#` starts a set #{...}, a short function #(...), a raw string #"..." (no escapes), or a tag #name before a form.
 * Run `tree-sitter generate --abi 14` after changing this, and commit src/ with it.
 */

const NAME = /[^\s,()\[\]{}";`~]+/;

module.exports = grammar({
  name: 'lunula',

  extras: $ => [/[\s,]/, $.comment],

  word: $ => $.symbol,

  rules: {
    source: $ => seq(optional($.shebang), repeat($._form)),

    shebang: _ => token(seq('#!', /.*/)),
    comment: _ => token(seq(';', /.*/)),

    _form: $ => choice(
      $.list, $.vector, $.map, $.set, $.short_fn,
      $.quote, $.quasiquote, $.unquote, $.unquote_splicing, $.deref, $.tagged,
      $.string, $.raw_string, $.number, $.keyword, $.nil, $.boolean, $.symbol,
    ),

    list: $ => seq('(', repeat($._form), ')'),
    vector: $ => seq('[', repeat($._form), ']'),
    map: $ => seq('{', repeat($._form), '}'),
    set: $ => seq('#{', repeat($._form), '}'),
    short_fn: $ => seq('#(', repeat($._form), ')'),

    quote: $ => seq("'", field('value', $._form)),
    quasiquote: $ => seq('`', field('value', $._form)),
    unquote: $ => seq('~', field('value', $._form)),
    unquote_splicing: $ => seq('~@', field('value', $._form)),
    deref: $ => seq('@', field('value', $._form)),
    tagged: $ => seq(field('tag', $.tag), field('value', $._form)),
    tag: _ => token(seq('#', /[a-zA-Z]/, /[^\s,()\[\]{}";`~]*/)),

    string: $ => seq('"', repeat(choice($._string_text, $.escape_sequence)), token.immediate('"')),
    _string_text: _ => token.immediate(prec(1, /[^"\\]+/)),
    escape_sequence: _ => token.immediate(seq('\\', choice(/u[0-9a-fA-F]{4}/, /x[0-9a-fA-F]{2}/, /[\s\S]/))),
    raw_string: _ => token(seq('#"', /[^"]*/, '"')),

    number: _ => token(prec(2, choice(
      seq(optional(/[+-]/), /[0-9]/, optional(/[^\s,()\[\]{}";`~]+/)),
      '##Inf', '##NaN', '##-Inf',
    ))),
    keyword: _ => token(prec(1, seq(':', /[^\s,()\[\]{}";`~]+/))),
    nil: _ => 'nil',
    boolean: _ => choice('true', 'false'),
    symbol: _ => token(choice(
      /[^\s,()\[\]{}";`~'@#:0-9+\-][^\s,()\[\]{}";`~]*/,
      /[+\-]([^\s,()\[\]{}";`~0-9][^\s,()\[\]{}";`~]*)?/,
      /#[^\s,()\[\]{}";`~a-zA-Z#!(\{"][^\s,()\[\]{}";`~]*/,
    )),
  },
});
