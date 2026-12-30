// What the validators say that isn't a reason to change Madi. `by` is who says it, `says` is the
// message and `about` is the page, if it matters.
export const KNOWN = [
    // Not in the standard of HTML
    { by: 'html-validate', says: /^aria-label-misuse:|Attribute "aria-/, why: 'Madi only checks the names of aria- attributes' },
    { by: 'html-validate', says: /<(embed|iframe)> is missing required "title"/, why: 'good for accessibility, but not in the standard' },
    { by: 'markuplint', says: /^no-ineffective-attr: The "shadowroot/, why: 'they do nothing without shadowrootmode, but are allowed' },
    { by: 'markuplint', says: /^link-types:/, why: 'the standard allows new link types that are written down elsewhere' },

    // The standard has changed since
    { by: 'html-validate', says: /<(div|noscript)> element is not permitted as content under <(select|optgroup)>|<(option|optgroup|hr)> element is not permitted as content under <div>|<legend> element is not permitted as content under <optgroup>/, about: /<select/, why: 'a select can have div, noscript and a legend now' },
    { by: 'html-validate', says: /<style> element is not permitted as content/, why: 'style is flow content now' },

    // What docs/html.md says that Madi doesn't check
    { by: 'markuplint', says: /^no-empty-table-track:|^no-table-/, why: 'if the rows and columns of a table add up' },
    { by: 'markuplint', says: /BCP47|"(media|style|sizes)" attribute (expects|must)/, why: 'languages, and CSS as text' },
    { by: 'markuplint', says: /attr-(mod|time)-datetime|"datetime" attribute (expects|must)|date string|^require-datetime:/, why: 'dates' },
    { by: 'markuplint', says: /^no-invalid-attr-value: The allow-list part/, why: 'allow of iframe' },
    { by: 'markuplint', says: /"integrity" attribute (expects|must)/, why: 'hashes' },

    // The validator is wrong
    { by: 'markuplint', says: /"name" attribute must not be empty/, about: /<slot/, why: 'name of slot can be any text' },
    { by: 'markuplint', says: /"slot" attribute must not be empty/, why: 'slot can be any text too' },
    { by: 'markuplint', says: /"fetchpriority" attribute is disallowed/, about: /src=[^>]*type="module"|type="module"[^>]*src=/, why: 'it can go on a module with src' },
    { by: 'markuplint', says: /"option" element is not allowed in the "datalist"/, about: /<datalist[^>]*><(script|template)/, why: 'these can come before an option' },
    { by: 'markuplint', says: /"ping" attribute expects/, why: 'an address can be relative' },
    { by: 'markuplint', says: /^no-ineffective-attr: The "src"/, about: /<iframe/, why: 'src is for browsers that do not know srcdoc' },
    { by: 'markuplint', says: /"tbody" element is not allowed in the "table"/, about: /<(script|template)/, why: 'these can be anywhere in a table' },
    { by: 'markuplint', says: /^permitted-contents: There is more content than it needs/, about: /<summary/, why: 'a summary can have many headings' },
    { by: 'html-validate', says: /Attribute "integrity" has invalid value/, why: 'an empty set of hashes is one' },
    { by: 'markuplint', says: /"autocomplete" attribute must not be empty/, why: 'a set of words can be empty' },
    { by: 'markuplint', says: /"referrerpolicy" attribute is disallowed/, about: /<iframe/, why: 'it does nothing without src, but is allowed' },
    { by: 'markuplint', says: /attribute expects space-separated list.*"alternate"|The content of the list expects either/, why: 'the standard allows new link types that are written down elsewhere' },
    { by: 'markuplint', says: /(text node|"[a-z1-6]+" element) is not allowed in the "summary"/, about: /<h[1-6]/, why: 'headings can be next to text there' },
    { by: 'markuplint', says: /text node is not allowed in the "select"/, about: /<select[^>]*><button/, why: 'the text is in the button' },
    { by: 'html-validate', says: /<(script|template)> element is not permitted as content under <hgroup>/, why: 'these can go there' },
    { by: 'html-validate', says: /Attribute "start" has invalid value "-/, why: 'a list can start below 0' },
    { by: 'html-validate', says: /<blockquote> element is not permitted as a descendant of <address>/, why: 'only sectioning content is not' },

    // The validators read the page like a browser, which moves or drops what's in the wrong place
    { by: 'Madi', says: /in (script|style|title|textarea|select), which only takes/, why: 'they see text, or nothing' },
    { by: 'Madi', says: /^Cannot put (caption|col|colgroup|tbody|td|tfoot|th|thead|tr|text|body|head|html) in /, why: 'they see something else' },

    // They don't have these rules
    { by: 'Madi', says: /^img needs alt/, why: 'docs/html.md says that Madi always wants it' },
    { by: 'Madi', says: /in (noscript|div), which only takes (link|button|option)/, why: 'what noscript and div take depends on what is around them' },
    { by: 'Madi', says: /^Cannot put selectedcontent in /, why: 'it only goes in the button of a select' },
    { by: 'Madi', says: /^meta needs one of name/, why: 'the standard wants exactly one' },
    { by: 'Madi', says: /^datalist can have either/, why: 'the standard wants either' },
    { by: 'Madi', says: /^caption has to come first/, why: 'the standard says it is the first child, so nothing goes before it' },
    { by: 'Madi', says: /^(coords of area|area needs coords)/, why: 'they are needed, and depend on shape' },
    { by: 'Madi', says: /nothing has that id$| cannot have spaces in it/, about: /<select/, why: 'they drop some elements in select' },
    { by: 'Madi', says: / in (canvas|ins|del|a|map|object|video|audio|slot|noscript), which only takes phrasing content$/, about: /<(legend|summary)/, why: 'something transparent only gets the phrasing part there' },
    { by: 'Madi', says: /^ruby needs an rt/, why: 'it is needed' },
    { by: 'Madi', says: /^select can only have a button if/, why: 'a list box has no button' },
    { by: 'Madi', says: /^track needs srclang/, why: 'it is needed for subtitles, which is what it is without a kind' },
    { by: 'Madi', says: / has no attribute /, about: /<select/, why: 'they drop some elements in select' },
    { by: 'Madi', says: /^itemprop of .* needs an itemscope around it/, about: /itemprop=[^>]*itemscope|itemscope[^>]*itemprop=/, why: 'an itemscope on the same element is another item' },
    { by: 'Madi', says: /^sizes of img needs srcset/, why: 'without it only auto is fine' },
    { by: 'Madi', says: /^name of form cannot be empty/, about: /<slot/, why: 'the one about slot above, from the other side' },
    { by: 'Madi', says: /^td has no attribute abbr/, why: 'only th has it' },
    { by: 'Madi', says: /^menu has no attribute label/, why: 'it is obsolete' },
    { by: 'Madi', says: /^label of option cannot be empty/, why: 'the standard says so' },
    { by: 'Madi', says: /^picture needs img/, why: 'it does nothing without one' },
    { by: 'Madi', says: /^rp in ruby/, why: 'these go around an rt' },
    { by: 'Madi', says: /^Cannot put rt in/, why: 'it only goes in ruby itself' },
    { by: 'Madi', says: /^sandbox of iframe cannot be/, why: 'the standard has a list' },
    { by: 'Madi', says: /^input with type .* cannot have form/, why: 'formaction and the like are only for submit and image' },
    { by: 'Madi', says: /^meter needs value/, why: 'it is needed' },
    { by: 'Madi', says: /^textarea needs cols with wrap hard/, why: 'it is needed' },
    { by: 'Madi', says: /^script can have either src or code/, why: 'comments would be fine, but Madi does not look for them' },
    { by: 'Madi', says: / in time without datetime$/, why: 'it can only have text then' },
];
