FROM nginx:alpine

RUN sed -i 's/listen       80;/listen       8000;/' /etc/nginx/conf.d/default.conf
COPY src/ /usr/share/nginx/html/

USER nginx
EXPOSE 8000
