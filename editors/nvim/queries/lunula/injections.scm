;; #html "..." is HTML
((tagged
  tag: (tag) @_tag
  value: (string) @injection.content)
  (#eq? @_tag "#html")
  (#offset! @injection.content 0 1 0 -1)
  (#set! injection.language "html"))

((comment) @injection.content
  (#set! injection.language "comment"))
