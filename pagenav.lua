-- {{< pagenav >}}: Back / Next buttons linking to the neighbouring pages.
-- Page order comes from website.navbar.left in _quarto.yml, so the buttons
-- always follow the navbar and need no list of their own.

local function file_name(path)
  return path:match("([^/\\]+)$")
end

local function nav_button(item, label, class)
  return pandoc.Link(label, pandoc.utils.stringify(item.href), "",
    pandoc.Attr("", { "btn", "btn-outline-primary", class }))
end

-- Website settings are not passed to shortcodes, so read the navbar from _quarto.yml.
local function navbar_items()
  local config_path = pandoc.path.join({ quarto.project.directory, "_quarto.yml" })
  local file = io.open(config_path, "r")
  if not file then
    error("pagenav: cannot open " .. config_path)
  end
  local yaml = file:read("a")
  file:close()
  local config = pandoc.read("---\n" .. yaml .. "\n---\n", "markdown").meta
  local items = config.website and config.website.navbar and config.website.navbar.left
  if not items then
    error("pagenav: website.navbar.left is missing from _quarto.yml")
  end
  return items
end

return {
  ["pagenav"] = function()
    if not quarto.doc.is_format("html") then
      return pandoc.Null()
    end

    local items = navbar_items()

    local current = file_name(quarto.doc.input_file)
    local index = nil
    for i, item in ipairs(items) do
      if pandoc.utils.stringify(item.href) == current then
        index = i
        break
      end
    end
    if not index then
      -- Pages outside the navbar (such as the included team bios) get no buttons.
      return pandoc.Null()
    end

    local buttons = {}
    local previous, following = items[index - 1], items[index + 1]
    if previous then
      table.insert(buttons, nav_button(previous, "← " .. pandoc.utils.stringify(previous.text), "page-nav-back"))
    end
    if following then
      table.insert(buttons, nav_button(following, pandoc.utils.stringify(following.text) .. " →", "page-nav-next"))
    end
    return pandoc.Div(pandoc.Plain(buttons), pandoc.Attr("", { "page-nav" }))
  end
}
